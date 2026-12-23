#include "TimelinePanel.h"
#include "AnimatorFields.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/scene/Components.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>

namespace ayana::editor {

using scene::EntityId;
using scene::kNoEntity;
using scene::Timeline;
using Kind = Timeline::Track::Kind;

namespace {
constexpr float kNames = 190.0f, kInset = 9.0f, kRuler = 22.0f, kRow = 26.0f, kStep = 0.05f;

float snapped(float seconds) { return std::max(0.0f, ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper ? std::round(seconds * 1000.0f) / 1000.0f : std::round(seconds / kStep) / (1.0f / kStep)); }

const char* kindIcon(Kind kind) {
    switch (kind) {
    case Kind::Camera: return icons::kVideo;
    case Kind::Field: return icons::kSlidersHorizontal;
    case Kind::Active: return icons::kEye;
    case Kind::Clip: return icons::kPlay;
    case Kind::Sound: return icons::kVolume;
    case Kind::Event: return icons::kFlag;
    }
    return icons::kFilm;
}

ImU32 kindColor(Kind kind) {
    const ThemeColors& c = colors();
    switch (kind) {
    case Kind::Camera: return c.kindCamera.u32();
    case Kind::Field: return c.kindMesh.u32();
    case Kind::Active: return c.statusOk.u32();
    case Kind::Clip: return c.kindSprite.u32();
    case Kind::Sound: return c.kindAudio.u32();
    case Kind::Event: return c.statusWarning.u32();
    }
    return c.textMuted.u32();
}

std::string titleOf(const Timeline::Track& t) {
    switch (t.kind) {
    case Kind::Camera: return "Camera";
    case Kind::Field: return std::format("{}  {}", t.object, t.field);
    case Kind::Active: return std::format("{}  active", t.object);
    case Kind::Clip: return std::format("{}  animation", t.object);
    case Kind::Sound: return t.group == scene::SoundGroup::Music ? "Music" : t.group == scene::SoundGroup::Voice ? "Voice" : "Sounds";
    case Kind::Event: return "Events";
    }
    return {};
}

u64 revisionOf(EditorContext& ctx, const std::string& path) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    return a ? a->revision : 0;
}

std::vector<std::string> cameras(const scene::Scene& s) {
    std::vector<std::string> out;
    for (const EntityId e : s.all())
        if (s.has<scene::CameraComponent>(e) && std::ranges::find(out, s.name(e)) == out.end()) out.push_back(s.name(e));
    return out;
}
} // namespace

TimelinePanel::TimelinePanel() : Panel("Timeline", "Timeline", icons::kFilm) {}

void TimelinePanel::follow(EditorContext& ctx) {
    std::string wanted = m_path;
    if (ctx.selectedAsset != m_lastAsset) {
        m_lastAsset = ctx.selectedAsset;
        if (assets::typeFromExtension(std::filesystem::path(m_lastAsset).extension().string()) == assets::AssetType::Timeline) wanted = m_lastAsset;
    }
    const auto playerOf = [&](EntityId e) { return ctx.scene && ctx.scene->exists(e) ? ctx.scene->get<scene::TimelinePlayer>(e) : nullptr; };
    if (ctx.selected != m_lastEntity) {
        m_lastEntity = ctx.selected;
        if (const auto* p = playerOf(ctx.selected); p && !p->timeline.empty()) wanted = p->timeline;
    }
    if (wanted != m_path) {
        m_path = wanted;
        m_revision = ~0ull;
        m_head = 0.0f;
        m_playing = m_preview = false;
        m_fit = true;
        select(-1, -1);
        stopSounds(ctx);
    }
    // Whose it is: the selected object, or else the first that plays it.
    if (const auto* p = playerOf(ctx.selected); p && p->timeline == m_path) m_owner = ctx.selected;
    if (const auto* p = playerOf(m_owner); !p || p->timeline != m_path) {
        m_owner = kNoEntity;
        if (ctx.scene && !m_path.empty())
            ctx.scene->world().view<scene::TimelinePlayer>().each([&](EntityId e, scene::TimelinePlayer& t) {
                if (m_owner == kNoEntity && t.timeline == m_path) m_owner = e;
            });
    }
}

bool TimelinePanel::reload(EditorContext& ctx) {
    const u64 revision = revisionOf(ctx, m_path);
    if (revision == m_revision) return true;
    const std::optional<std::string> text = readAsset(ctx, m_path);
    if (!text) return false;
    m_revision = revision;
    m_errors.clear();
    m_timeline = scene::parseTimeline(*text, m_errors);
    m_drag = Drag::None;
    // Undo may have taken away what was selected.
    if (m_track >= static_cast<int>(m_timeline.tracks.size())) select(-1, -1);
    else if (m_track >= 0 && m_item >= static_cast<int>(m_timeline.tracks[static_cast<usize>(m_track)].items.size())) m_item = -1;
    return true;
}

void TimelinePanel::save(EditorContext& ctx, const char* what) {
    if (!ctx.assetOps.writeText) return;
    const std::string name = std::format("{} in {}", what, std::filesystem::path(m_path).filename().string());
    if (std::string e = ctx.assetOps.writeText(m_path, scene::writeTimeline(m_timeline), name); !e.empty()) log::error("{}", e);
    m_revision = revisionOf(ctx, m_path);
}

void TimelinePanel::seek(float seconds) {
    m_playing = false;
    m_preview = true;
    m_head = std::clamp(seconds, 0.0f, std::max(m_timeline.seconds(), 0.0f));
}

void TimelinePanel::stopSounds(EditorContext& ctx) {
    for (const audio::Voice v : m_voices)
        if (ctx.audio) ctx.audio->stop(v);
    m_voices.clear();
}

void TimelinePanel::advance(EditorContext& ctx, float dt) {
    if (!m_playing) return;
    const float end = m_timeline.seconds(), before = m_head;
    m_head = std::min(m_head + dt, end);
    if (ctx.audio)
        for (const Track& t : m_timeline.tracks)
            if (t.kind == Kind::Sound)
                for (const Item& i : t.items)
                    if ((i.at > before || (before == 0.0f && i.at == 0.0f)) && i.at <= m_head) m_voices.push_back(ctx.audio->play(i.name, {.volume = i.amount}));
    if (m_head >= end) m_playing = false;
}

// The preview covers what's being edited, so it ends when that changes: an object under a track is dragged, or a value set.
void TimelinePanel::watchScene(EditorContext& ctx) {
    std::vector<math::vec4> now;
    if (ctx.scene && m_preview)
        for (const Track& t : m_timeline.tracks) {
            const EntityId e = t.kind == Kind::Field ? objectOf(ctx, t) : kNoEntity;
            std::string ignored;
            const auto field = ctx.scene->exists(e) ? scene::timelineField(*ctx.scene, e, t.field, ignored) : std::nullopt;
            now.push_back(field ? scene::readTimelineField(*ctx.scene, e, *field) : math::vec4{});
        }
    const auto same = [](const math::vec4& a, const math::vec4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; };
    if (m_preview && now.size() == m_scene.size() && !std::ranges::equal(now, m_scene, same)) {
        m_preview = m_playing = false;
        stopSounds(ctx);
    }
    m_scene = std::move(now);
}

EntityId TimelinePanel::objectOf(EditorContext& ctx, const Track& t) const { return ctx.scene ? scene::timelineObject(*ctx.scene, m_owner, t.object) : kNoEntity; }

std::string TimelinePanel::nameFor(EditorContext& ctx, EntityId e) const {
    if (e == m_owner) return ".";
    std::string name = ctx.scene->name(e);
    for (EntityId up = ctx.scene->parent(e); scene::timelineObject(*ctx.scene, m_owner, name) != e && ctx.scene->exists(up); up = ctx.scene->parent(up))
        name = ctx.scene->name(up) + "/" + name;
    if (scene::timelineObject(*ctx.scene, m_owner, name) != e) log::warn("Timeline: another object is called '{}' too, and the track takes that one. Rename one of them.", name);
    return name;
}

std::string TimelinePanel::problem(EditorContext& ctx, const Track& t) const {
    if (!ctx.scene) return {};
    if (t.kind == Kind::Camera) {
        for (const Item& i : t.items)
            if (const EntityId e = scene::timelineObject(*ctx.scene, m_owner, i.name); !i.name.empty() && (!ctx.scene->exists(e) || !ctx.scene->has<scene::CameraComponent>(e)))
                return std::format("There's no camera called '{}' in the scene", i.name);
        return {};
    }
    if (t.kind == Kind::Sound || t.kind == Kind::Event) return {};
    const EntityId e = objectOf(ctx, t);
    if (!ctx.scene->exists(e)) return std::format("There's no object called '{}' in the scene", t.object);
    std::string error;
    if (t.kind == Kind::Field) {
        const auto field = scene::timelineField(*ctx.scene, e, t.field, error);
        if (field && field->width != t.width && !t.items.empty()) error = std::format("{} has {} numbers, and its keys {}", t.field, field->width, t.width);
    }
    if (t.kind == Kind::Clip && !ctx.scene->has<scene::Animator3D>(e) && !ctx.scene->has<scene::Animator2D>(e)) error = "It has no Animator 3D or Animator 2D";
    return error;
}

void TimelinePanel::addTrack(EditorContext& ctx, Track track) {
    m_timeline.tracks.push_back(std::move(track));
    select(static_cast<int>(m_timeline.tracks.size()) - 1, -1);
    save(ctx, "Add Track");
}

void TimelinePanel::removeTrack(EditorContext& ctx, int track) {
    m_timeline.tracks.erase(m_timeline.tracks.begin() + track);
    select(-1, -1);
    save(ctx, "Remove Track");
}

void TimelinePanel::addItem(EditorContext& ctx, int index, float at) {
    Track& t = m_timeline.tracks[static_cast<usize>(index)];
    Item item{.at = snapped(at)};
    switch (t.kind) {
    case Kind::Camera: {
        const auto all = ctx.scene ? cameras(*ctx.scene) : std::vector<std::string>{};
        const EntityId e = ctx.scene && ctx.scene->exists(ctx.selected) && ctx.scene->has<scene::CameraComponent>(ctx.selected) ? ctx.selected : kNoEntity;
        item.name = e != kNoEntity ? nameFor(ctx, e) : all.empty() ? std::string() : all.back();
        break;
    }
    case Kind::Field: {
        const EntityId e = objectOf(ctx, t);
        std::string error;
        const auto field = ctx.scene && ctx.scene->exists(e) ? scene::timelineField(*ctx.scene, e, t.field, error) : std::nullopt;
        if (!field) {
            log::warn("Timeline: {}", problem(ctx, t));
            return;
        }
        if (t.items.empty()) t.width = field->width;
        // Between keys, what the timeline has there; else how the object is.
        const i32 before = scene::timelineItem(t, item.at);
        const bool between = before >= 0 && before + 1 < static_cast<i32>(t.items.size());
        item.value = between ? scene::timelineValue(t, item.at) : scene::readTimelineField(*ctx.scene, e, *field);
        if (between) item.ease = t.items[static_cast<usize>(before)].ease;
        else if (field->steps) item.ease = Timeline::Ease::Step;
        break;
    }
    case Kind::Active: {
        const i32 before = scene::timelineItem(t, item.at);
        item.value.x = before >= 0 && t.items[static_cast<usize>(before)].value.x != 0.0f ? 0.0f : 1.0f;
        break;
    }
    case Kind::Clip: {
        const auto clips = ctx.clipsOf && ctx.scene ? ctx.clipsOf(objectOf(ctx, t)) : std::vector<std::string>{};
        item.name = clips.empty() ? std::string() : clips.front();
        item.amount = t.items.empty() ? 0.0f : 0.2f;
        break;
    }
    case Kind::Sound: {
        item.amount = 1.0f;
        if (ctx.assets)
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == assets::AssetType::Audio && item.name.empty()) item.name = a->path;
        if (item.name.empty()) {
            log::warn("Timeline: the project has no sounds yet. Drop some into Assets first.");
            return;
        }
        break;
    }
    case Kind::Event:
        item.name = "event";
        m_name = true;
        break;
    }
    const auto after = std::ranges::upper_bound(t.items, item.at, {}, &Item::at);
    const int place = static_cast<int>(after - t.items.begin());
    t.items.insert(after, std::move(item));
    if (m_timeline.length > 0.0f) m_timeline.length = std::max(m_timeline.length, t.items[static_cast<usize>(place)].at);
    select(index, place);
    save(ctx, t.kind == Kind::Field ? "Add Key" : "Add to Timeline");
}

bool TimelinePanel::removeItem(EditorContext& ctx) {
    if (ImGui::GetFrameCount() - m_focusedAt > 2 || m_track < 0 || m_item < 0) return false; // the keyboard is somewhere else
    auto& items = m_timeline.tracks[static_cast<usize>(m_track)].items;
    items.erase(items.begin() + m_item);
    m_item = -1;
    save(ctx, "Delete from Timeline");
    return true;
}

void TimelinePanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    follow(ctx);
    if (m_path.empty() || !reload(ctx)) {
        const int pressed = ui::emptyState(icon(), m_path.empty() ? "No timeline open" : "This file can't be read", "Select an object with a Timeline, or a timeline in Assets.",
                                           {{"##newTimeline", icons::kPlus, "New Timeline"}});
        ui::debugRect("cutscene.new");
        if (pressed == 0 && ctx.assetOps.newTimeline)
            if (std::string p = ctx.assetOps.newTimeline(""); !p.empty()) ctx.selectedAsset = p;
        return;
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        m_focusedAt = ImGui::GetFrameCount();
        ctx.deleteInTool = [this, &ctx] { return removeItem(ctx); };
        if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            if (!m_playing && m_head >= m_timeline.seconds()) m_head = 0.0f;
            m_playing = !m_playing;
            m_preview = true;
        }
    }
    scene::TimelinePlayer* live = ctx.playing && ctx.scene && ctx.scene->exists(m_owner) ? ctx.scene->get<scene::TimelinePlayer>(m_owner) : nullptr;
    if (live) { // the game's own
        m_playing = m_preview = false;
        if (m_drag != Drag::Head) m_head = live->time;
    }
    if (!m_playing && !m_voices.empty()) stopSounds(ctx);
    advance(ctx, ImGui::GetIO().DeltaTime);
    watchScene(ctx);
    for (const std::string& e : m_errors) ImGui::TextColored(c.statusError.vec4(), "%s", e.c_str());
    drawToolbar(ctx);
    // A key has the most to set: in a narrow panel that takes a second line.
    const bool key = m_track >= 0 && m_timeline.tracks[static_cast<usize>(m_track)].kind == Kind::Field;
    m_two = key && ImGui::GetContentRegionAvail().x < 440.0f + 66.0f * static_cast<float>(m_timeline.tracks[static_cast<usize>(m_track)].width);
    const float item = m_track >= 0 && m_item >= 0 ? metrics().inputHeight * (m_two ? 2.0f : 1.0f) + (m_two ? 16.0f : 10.0f) : 0.0f;
    drawTracks(ctx, std::max(kRuler + kRow, ImGui::GetContentRegionAvail().y - item));
    if (item > 0.0f) drawItem(ctx);
    if (live && m_drag == Drag::Head) live->time = m_head; // scrubbed while the game runs
    if (m_preview) ctx.timeline = {.path = m_path, .timeline = &m_timeline, .owner = m_owner, .seconds = m_head, .frame = ImGui::GetFrameCount()};
}

void TimelinePanel::drawToolbar(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = m.inputHeight;
    if (ui::iconButton("##start", icons::kChevronLeft, h, "To the start")) seek(0.0f);
    ui::debugRect("cutscene.start");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##play", m_playing ? icons::kPause : icons::kPlay, h, m_playing ? "Pause (Space)" : "Play it here (Space)")) {
        if (!m_playing && m_head >= m_timeline.seconds()) m_head = 0.0f;
        m_playing = !m_playing;
        m_preview = true;
    }
    ui::debugRect("cutscene.play");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##preview", icons::kEye, h, "Show the playhead's moment in the Scene and Game views. It ends when you change an object that a track moves", m_preview)) {
        m_preview = !m_preview;
        m_playing = m_playing && m_preview;
    }
    ui::debugRect("cutscene.preview");
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(fonts().mono, m.fontMono);
    ImGui::TextColored(c.textMuted.vec4(), "%.2f /", static_cast<double>(m_head));
    ImGui::PopFont();
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::SetNextItemWidth(64.0f);
    float length = m_timeline.seconds();
    if (ui::dragFloat("##length", &length, 0.05f, 0.05f, 3600.0f, "%.2f s")) m_timeline.length = std::max(length, 0.05f);
    if (ImGui::IsItemDeactivatedAfterEdit()) save(ctx, "Change Length");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How long it is. Items after it aren't reached");
    ImGui::SameLine(0.0f, 8.0f);
    if (ui::secondaryButton("##addTrack", icons::kPlus, "Track", {0.0f, h})) ui::openMenu("##tracks");
    ui::debugRect("cutscene.add-track");
    ImGui::SameLine(0.0f, 6.0f);
    const bool any = m_track >= 0;
    if (ui::secondaryButton("##addItem", icons::kPlus, any && m_timeline.tracks[static_cast<usize>(m_track)].kind == Kind::Field ? "Key" : "Item", {0.0f, h}, !any)) addItem(ctx, m_track, m_head);
    ui::debugRect("cutscene.add-item");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adds to the selected track, at the playhead. Or double-click where you want it");
    ImGui::SameLine(0.0f, 10.0f);
    const std::string file = std::filesystem::path(m_path).filename().string();
    if (ImGui::GetContentRegionAvail().x >= ImGui::CalcTextSize(file.c_str()).x) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textFaint.vec4(), "%s", file.c_str());
        if (m_owner == kNoEntity && ImGui::IsItemHovered()) ImGui::SetTooltip("No object in this scene plays it. Add a Timeline component to one");
    } else {
        ImGui::NewLine();
    }
    drawTrackMenu(ctx);
}

void TimelinePanel::drawTrackMenu(EditorContext& ctx) {
    if (!ui::beginPopup("##tracks", 180.0f)) return;
    const EntityId e = ctx.scene && ctx.scene->exists(ctx.selected) ? ctx.selected : kNoEntity;
    if (e != kNoEntity) {
        ui::menuHeading(ctx.scene->name(e));
        std::string group;
        bool shown = false;
        for (const std::string& path : scene::timelineFields(*ctx.scene, e)) {
            const usize dot = path.find('.');
            if (dot == std::string::npos) {
                const std::string label = std::string(1, static_cast<char>(std::toupper(path[0]))) + path.substr(1);
                if (ui::menuItem(label.c_str())) addTrack(ctx, {.kind = Kind::Field, .object = nameFor(ctx, e), .field = path, .width = 3});
                ui::debugRect("track." + path);
                continue;
            }
            const std::string head = path.substr(0, dot);
            if (head != group) {
                if (shown) ui::endMenu();
                group = head;
                shown = ui::beginMenu(group.c_str());
            }
            if (shown && ui::menuItem(path.substr(dot + 1).c_str())) addTrack(ctx, {.kind = Kind::Field, .object = nameFor(ctx, e), .field = path});
        }
        if (shown) ui::endMenu();
        if (ui::menuItem("Active")) addTrack(ctx, {.kind = Kind::Active, .object = nameFor(ctx, e)});
        if ((ctx.scene->has<scene::Animator3D>(e) || ctx.scene->has<scene::Animator2D>(e)) && ui::menuItem("Animation")) addTrack(ctx, {.kind = Kind::Clip, .object = nameFor(ctx, e)});
        ui::menuSeparator();
    } else {
        ui::menuItem("Select an object for its own tracks", nullptr, false, false);
        ui::menuSeparator();
    }
    if (ui::menuItem("Camera")) addTrack(ctx, {.kind = Kind::Camera});
    ui::debugRect("track.camera");
    if (ui::menuItem("Sounds")) addTrack(ctx, {.kind = Kind::Sound});
    if (ui::menuItem("Music")) addTrack(ctx, {.kind = Kind::Sound, .group = scene::SoundGroup::Music});
    if (ui::menuItem("Voice")) addTrack(ctx, {.kind = Kind::Sound, .group = scene::SoundGroup::Voice});
    if (ui::menuItem("Events")) addTrack(ctx, {.kind = Kind::Event});
    ui::debugRect("track.events");
    ui::endPopup();
}

void TimelinePanel::drawTracks(EditorContext& ctx, float height) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.vec4());
    ImGui::BeginChild("##tracks", {0.0f, height}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGuiIO& io = ImGui::GetIO();
    const float seconds = std::max(m_timeline.seconds(), 1.0f);
    const ImVec2 corner = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const float inside = ImGui::GetContentRegionAvail().x, room = inside - kNames - kInset - 16.0f;
    if (m_fit && room > 50.0f) {
        m_scale = room / seconds;
        m_fit = false;
    }
    const auto& tracks = m_timeline.tracks;
    const float rows = static_cast<float>(tracks.size()) * kRow;
    const ImVec2 origin = ImGui::GetCursorScreenPos(); // scrolls
    ImGui::InvisibleButton("##area", {std::max(inside, kNames + kInset + seconds * m_scale + 14.0f), std::max(kRuler + rows + 4.0f, height - 16.0f)});
    const bool hovered = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated();
    const bool active = ImGui::IsItemActive();
    const float left = corner.x + kNames, right = corner.x + size.x, top = corner.y, bottom = corner.y + size.y;
    const auto x = [&](float at) { return origin.x + kNames + kInset + at * m_scale; };
    const ImVec2 mouse = io.MousePos;
    const float at = ImGui::IsMousePosValid(&mouse) ? (mouse.x - origin.x - kNames - kInset) / m_scale : 0.0f;
    const auto rowY = [&](usize i) { return origin.y + kRuler + static_cast<float>(i) * kRow; };
    if (hovered && io.MouseWheel != 0.0f) {
        if (io.KeyCtrl || io.KeySuper || io.KeyAlt) { // about what's under the mouse
            const float before = m_scale;
            m_scale = std::clamp(m_scale * std::pow(1.15f, io.MouseWheel), std::max(room, 50.0f) / seconds * 0.5f, 800.0f);
            ImGui::SetScrollX(std::max(0.0f, ImGui::GetScrollX() + at * (m_scale - before)));
        } else {
            ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseWheel * kRow);
        }
    }
    if (hovered && io.MouseWheelH != 0.0f) ImGui::SetScrollX(ImGui::GetScrollX() - io.MouseWheelH * 40.0f);

    // How far an item goes: to the next one, or the end. Keys, sounds and events are only a moment.
    const auto lasts = [](Kind k) { return k == Kind::Camera || k == Kind::Clip || k == Kind::Active; };
    const auto until = [&](const Track& t, usize i) { return i + 1 < t.items.size() ? t.items[i + 1].at : std::max(seconds, t.items[i].at); };

    // What's under the mouse.
    int overTrack = -1, overItem = -1;
    const bool overNames = hovered && mouse.x < left, overRuler = hovered && !overNames && mouse.y < top + kRuler;
    if (hovered && !overRuler && mouse.y >= top + kRuler)
        for (usize i = 0; i < tracks.size(); ++i) {
            if (mouse.y < rowY(i) || mouse.y >= rowY(i) + kRow) continue;
            overTrack = static_cast<int>(i);
            for (usize k = 0; k < tracks[i].items.size() && !overNames; ++k) {
                const float a = x(tracks[i].items[k].at);
                if (lasts(tracks[i].kind) ? mouse.x >= a - 3.0f && mouse.x < x(until(tracks[i], k)) - 3.0f : std::abs(mouse.x - a) <= 7.0f) overItem = static_cast<int>(k);
            }
        }
    if (pressed) {
        if (overRuler) {
            m_drag = Drag::Head;
            m_preview = !ctx.playing;
            m_playing = false;
        } else {
            select(overTrack, overItem);
            if (overItem >= 0) {
                m_drag = Drag::Item;
                m_moved = false;
                m_dragItem = overItem;
                m_before = m_timeline;
                m_grab = at - tracks[static_cast<usize>(overTrack)].items[static_cast<usize>(overItem)].at;
            }
        }
    }
    if (overTrack >= 0 && overItem < 0 && !overNames && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) addItem(ctx, overTrack, at);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && overTrack >= 0) {
        select(overTrack, overItem);
        ImGui::OpenPopup("##track");
    }
    if (m_drag == Drag::Head) {
        m_head = std::clamp(snapped(at), 0.0f, m_timeline.seconds());
        if (!active) m_drag = Drag::None;
    } else if (m_drag == Drag::Item) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            m_timeline = m_before;
            m_drag = Drag::None;
        } else {
            m_moved = m_moved || ImGui::IsMouseDragging(ImGuiMouseButton_Left);
            if (m_moved && m_track >= 0 && m_item >= 0) { // from how it was, so that it passes the others and comes back
                const Track& was = m_before.tracks[static_cast<usize>(m_track)];
                Track moved = was;
                Item one = was.items[static_cast<usize>(m_dragItem)];
                moved.items.erase(moved.items.begin() + m_dragItem);
                one.at = std::min(snapped(at - m_grab), m_timeline.length > 0.0f ? m_timeline.length : FLT_MAX);
                const auto place = std::ranges::upper_bound(moved.items, one.at, {}, &Item::at);
                m_item = static_cast<int>(place - moved.items.begin());
                moved.items.insert(place, one);
                m_timeline.tracks[static_cast<usize>(m_track)] = std::move(moved);
            }
            if (!active) {
                m_drag = Drag::None;
                if (m_moved && m_timeline != m_before) save(ctx, "Move in Timeline");
            }
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // The rows.
    dl->PushClipRect({corner.x, top + kRuler}, {right, bottom}, true);
    for (usize i = 0; i < tracks.size(); ++i) {
        const Track& t = tracks[i];
        const float y = rowY(i), mid = y + kRow * 0.5f;
        const bool on = m_track == static_cast<int>(i);
        if (on) dl->AddRectFilled({corner.x, y}, {right, y + kRow}, c.bgRaised.u32());
        dl->AddLine({corner.x, y + kRow - 0.5f}, {right, y + kRow - 0.5f}, c.borderPanel.u32());
        const ImU32 color = kindColor(t.kind);
        dl->PushClipRect({left, y}, {right, y + kRow}, true);
        for (usize k = 0; k < t.items.size(); ++k) {
            const Item& item = t.items[k];
            const float a = x(item.at), b = lasts(t.kind) ? x(until(t, k)) : a;
            ui::debugRect(std::format("cutscene.item.{}.{}", i, k), {a - 5.0f, mid - 5.0f}, {a + 5.0f, mid + 5.0f});
            const bool picked = on && m_item == static_cast<int>(k), over = overTrack == static_cast<int>(i) && overItem == static_cast<int>(k);
            const ImU32 edge = picked ? c.uiSelection.u32() : over ? c.textPrimary.u32() : c.borderControl.u32();
            if (lasts(t.kind)) {
                if (t.kind == Kind::Active && item.value.x == 0.0f) {
                    dl->AddLine({a, mid}, {b - 2.0f, mid}, picked ? edge : c.borderControl.u32(), 2.0f);
                    dl->AddCircleFilled({a, mid}, 4.0f, edge);
                    continue;
                }
                const ImVec2 p{a, y + 3.0f}, q{std::max(a + 4.0f, b - 1.0f), y + kRow - 4.0f};
                dl->AddRectFilled(p, q, over ? c.bgHover.u32() : c.button.u32(), m.radiusSmall);
                dl->AddRectFilled(p, {p.x + 3.0f, q.y}, color, m.radiusSmall);
                if (t.kind != Kind::Active && item.amount > 0.0f) // the blend: a slope
                    dl->AddLine({a, q.y}, {std::min(x(item.at + item.amount), q.x), p.y}, color, 1.5f);
                dl->AddRect(p, q, edge, m.radiusSmall, picked ? 2.0f : 1.0f);
                dl->PushClipRect(p, {q.x - 3.0f, q.y}, true);
                const char* none = t.kind == Kind::Camera ? "the game's camera" : t.kind == Kind::Clip ? "its own" : "on";
                ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + 8.0f, mid - m.fontCaption * 0.5f - 1.5f}, c.textPrimary.u32(), item.name.empty() ? std::string_view(none) : item.name);
                dl->PopClipRect();
                continue;
            }
            if (t.kind == Kind::Field) {
                if (k + 1 < t.items.size()) dl->AddLine({a, mid}, {x(t.items[k + 1].at), mid}, item.ease == Timeline::Ease::Step ? c.borderControl.u32() : color, item.ease == Timeline::Ease::Step ? 1.0f : 2.0f);
            } else {
                const float next = k + 1 < t.items.size() ? x(t.items[k + 1].at) - 8.0f : right;
                dl->PushClipRect({a, y}, {std::max(a, next), y + kRow}, true);
                const std::string name = t.kind == Kind::Sound ? std::filesystem::path(item.name).stem().string() : item.name;
                ui::drawText(dl, fonts().regular, m.fontCaption, {a + 9.0f, mid - m.fontCaption * 0.5f - 1.5f}, c.textSecondary.u32(), name);
                dl->PopClipRect();
            }
            const ImVec2 diamond[4] = {{a, mid - 6.0f}, {a + 6.0f, mid}, {a, mid + 6.0f}, {a - 6.0f, mid}};
            dl->AddConvexPolyFilled(diamond, 4, picked ? c.uiSelection.u32() : over ? c.textPrimary.u32() : color);
        }
        dl->PopClipRect();
    }
    // The names, over what has scrolled under them.
    for (usize i = 0; i < tracks.size(); ++i) {
        const float y = rowY(i), mid = y + kRow * 0.5f;
        dl->AddRectFilled({corner.x, y}, {left - 1.0f, y + kRow - 1.0f}, m_track == static_cast<int>(i) ? c.bgSelected.u32() : c.bgPanel.u32());
        const std::string wrong = problem(ctx, tracks[i]);
        ui::drawIcon(dl, wrong.empty() ? kindIcon(tracks[i].kind) : icons::kTriangleAlert, {corner.x + 14.0f, mid}, 13.0f, wrong.empty() ? kindColor(tracks[i].kind) : c.statusWarning.u32());
        dl->PushClipRect({corner.x, y}, {left - 6.0f, y + kRow}, true);
        ui::drawText(dl, fonts().regular, m.fontUi, {corner.x + 28.0f, mid - m.fontUi * 0.5f - 1.5f}, (wrong.empty() ? c.textPrimary : c.textMuted).u32(), titleOf(tracks[i]));
        dl->PopClipRect();
        ui::debugRect(std::format("cutscene.track.{}", i), {corner.x, y}, {left, y + kRow});
        ui::debugRect(std::format("cutscene.lane.{}", i), {x(0.0f), y}, {x(seconds), y + kRow});
        if (overNames && overTrack == static_cast<int>(i)) ImGui::SetTooltip("%s", wrong.empty() ? titleOf(tracks[i]).c_str() : wrong.c_str());
    }
    if (tracks.empty())
        ui::drawText(dl, fonts().regular, m.fontUi, {left + 12.0f, top + kRuler + 12.0f}, c.textMuted.u32(), "Add a track: select an object, then + Track");
    dl->PopClipRect();
    // The ruler, which stays on top.
    dl->AddRectFilled({corner.x, top}, {right, top + kRuler}, c.bgPanel.u32());
    dl->AddLine({corner.x, top + kRuler - 0.5f}, {right, top + kRuler - 0.5f}, c.borderControl.u32());
    dl->PushClipRect({left, top}, {right, bottom}, true);
    float step = 0.1f;
    for (const float s : {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f, 60.0f, 300.0f}) {
        step = s;
        if (s * m_scale >= 46.0f) break;
    }
    for (i32 i = 0; static_cast<float>(i) * step <= seconds + 0.001f; ++i) {
        const float s = static_cast<float>(i) * step, tick = IM_ROUND(x(s)) + 0.5f;
        if (tick < left - 1.0f || tick > right) continue;
        dl->AddLine({tick, top + kRuler - 7.0f}, {tick, top + kRuler}, c.borderControl.u32());
        ui::drawText(dl, fonts().mono, m.fontCaption - 1.0f, {tick + 3.0f, top + 3.0f}, c.textFaint.u32(), std::format("{:g}", s));
    }
    const float end = x(m_timeline.seconds()), head = IM_ROUND(x(m_head)) + 0.5f;
    dl->AddRectFilled({end, top}, {std::max(end, right), bottom}, c.bgWindow.withAlpha(0.45f).u32()); // past its end
    const ImU32 headColor = m_preview ? c.accent.u32() : c.textPrimary.u32();
    dl->AddLine({head, top + 8.0f}, {head, bottom}, headColor);
    dl->AddTriangleFilled({head - 5.0f, top + 2.0f}, {head + 5.0f, top + 2.0f}, {head, top + 10.0f}, headColor);
    dl->PopClipRect();
    ui::debugRect("cutscene.ruler", {x(0.0f), top}, {x(seconds), top + kRuler});
    dl->AddLine({left - 0.5f, top}, {left - 0.5f, bottom}, c.borderControl.u32());

    if (ui::beginPopup("##track")) {
        if (m_item >= 0 && ui::menuItem("Delete", "Del")) {
            m_focusedAt = ImGui::GetFrameCount();
            removeItem(ctx);
        }
        if (m_track >= 0) {
            const EntityId e = objectOf(ctx, tracks[static_cast<usize>(m_track)]);
            if (ctx.scene && ctx.scene->exists(e) && ui::menuItem("Select Object")) ctx.selectOnly(e);
            if (ui::menuItem("Move Up", nullptr, false, m_track > 0)) {
                std::swap(m_timeline.tracks[static_cast<usize>(m_track)], m_timeline.tracks[static_cast<usize>(m_track) - 1]);
                select(m_track - 1, m_item);
                save(ctx, "Move Track");
            }
            if (ui::menuItem("Remove Track")) removeTrack(ctx, m_track);
        }
        ui::endPopup();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void TimelinePanel::drawItem(EditorContext& ctx) {
    if (m_track < 0 || m_item < 0 || m_track >= static_cast<int>(m_timeline.tracks.size())) return;
    Track& t = m_timeline.tracks[static_cast<usize>(m_track)];
    if (m_item >= static_cast<int>(t.items.size())) return;
    Item& item = t.items[static_cast<usize>(m_item)];
    const ThemeColors& c = colors();
    const float h = metrics().inputHeight;
    ImGui::PushID(m_track * 4096 + m_item);
    ImGui::Dummy({0.0f, 1.0f});
    bool first = true;
    const auto label = [&](const char* text) {
        if (!first) ImGui::SameLine(0.0f, 12.0f);
        first = false;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textSecondary.vec4(), "%s", text);
        ImGui::SameLine(0.0f, 6.0f);
    };
    const auto number = [&](const char* id, float& v, float lo, float width, const char* what, const char* format = "%.2f") {
        ImGui::SetNextItemWidth(width);
        ui::dragFloat(id, &v, 0.02f, lo, FLT_MAX, format);
        if (ImGui::IsItemDeactivatedAfterEdit()) save(ctx, what);
        ui::debugRect(std::string("cutscene.") + (id + 2));
    };
    label("At");
    ImGui::SetNextItemWidth(56.0f);
    float at = item.at;
    ui::dragFloat("##at", &at, 0.02f, 0.0f, 3600.0f, "%.2f");
    if (ImGui::IsItemActive()) {
        const usize i = static_cast<usize>(m_item); // between the ones beside it, so its place in the list stays
        item.at = std::clamp(at, i > 0 ? t.items[i - 1].at : 0.0f, i + 1 < t.items.size() ? t.items[i + 1].at : 3600.0f);
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) save(ctx, "Move in Timeline");
    switch (t.kind) {
    case Kind::Camera: {
        label("Shows");
        if (nameCombo("##camera", item.name, ctx.scene ? cameras(*ctx.scene) : std::vector<std::string>{}, "The game's camera", 170.0f)) save(ctx, "Change Camera");
        label("Blend");
        number("##blend", item.amount, 0.0f, 56.0f, "Change Blend", "%.2f s");
        break;
    }
    case Kind::Field: {
        const EntityId e = objectOf(ctx, t);
        std::string error;
        const auto field = ctx.scene && ctx.scene->exists(e) ? scene::timelineField(*ctx.scene, e, t.field, error) : std::nullopt;
        label("Value");
        for (i32 i = 0; i < t.width; ++i) {
            if (i) ImGui::SameLine(0.0f, 4.0f);
            ImGui::PushID(i);
            number("##value", (&item.value.x)[i], -FLT_MAX, 62.0f, "Change Key", "%.3g");
            ImGui::PopID();
        }
        first = m_two;
        label("Then");
        ImGui::SetNextItemWidth(86.0f);
        static constexpr std::pair<Timeline::Ease, const char*> kEases[] = {{Timeline::Ease::Step, "Hold"},  {Timeline::Ease::Linear, "Even"}, {Timeline::Ease::Smooth, "Smooth"},
                                                                            {Timeline::Ease::In, "Speed Up"}, {Timeline::Ease::Out, "Slow Down"}, {Timeline::Ease::Curve, "Curve"}};
        if (ui::beginCombo("##ease", kEases[static_cast<usize>(item.ease)].second)) {
            for (const auto& [ease, name] : kEases)
                if (ui::comboItem(name, item.ease == ease) && item.ease != ease) {
                    item.ease = ease;
                    save(ctx, "Change Key");
                }
            ui::endCombo();
        }
        ImGui::SameLine(0.0f, 12.0f);
        if (ui::secondaryButton("##take", nullptr, "Take from Scene", {0.0f, h}, !field)) {
            item.value = scene::readTimelineField(*ctx.scene, e, *field);
            t.width = field->width;
            save(ctx, "Change Key");
        }
        ui::debugRect("cutscene.take");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The key becomes how the object is in the scene now");
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::secondaryButton("##put", nullptr, "Put into Scene", {0.0f, h}, !field || ctx.playing)) {
            scene::writeTimelineField(*ctx.scene, e, *field, item.value);
            ctx.commands->markEdit("Put Key into Scene");
        }
        ui::debugRect("cutscene.put");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The object becomes as the key has it, to change it there and take it back");
        break;
    }
    case Kind::Active: {
        label("On");
        bool on = item.value.x != 0.0f;
        if (ui::checkboxField("##on", on)) {
            item.value.x = on ? 1.0f : 0.0f;
            save(ctx, "Change Item");
        }
        break;
    }
    case Kind::Clip: {
        label("Plays");
        if (nameCombo("##clip", item.name, ctx.clipsOf ? ctx.clipsOf(objectOf(ctx, t)) : std::vector<std::string>{}, "Its own", 170.0f)) save(ctx, "Change Animation");
        label("Fade");
        number("##fade", item.amount, 0.0f, 56.0f, "Change Fade", "%.2f s");
        label("Loop");
        if (ui::checkboxField("##loop", item.loop)) save(ctx, "Change Animation");
        break;
    }
    case Kind::Sound: {
        label("Plays");
        std::string path = item.name;
        if (assetCombo(ctx, "##sound", path, assets::AssetType::Audio, 200.0f) && !path.empty()) {
            item.name = path;
            save(ctx, "Change Sound");
        }
        label("Volume");
        number("##volume", item.amount, 0.0f, 56.0f, "Change Volume");
        break;
    }
    case Kind::Event:
        label("Name");
        if (m_name) ImGui::SetKeyboardFocusHere();
        m_name = false;
        if (textField("##name", item.name, 160.0f, "name")) {
            if (item.name.empty()) item.name = "event";
            save(ctx, "Rename Event");
        }
        ui::debugRect("cutscene.name");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textMuted.vec4(), "Scripts hear it with events.on");
        break;
    }
    ImGui::PopID();
}

} // namespace ayana::editor
