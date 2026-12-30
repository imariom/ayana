// The Inspector for assets without import settings: what a sound, a font, a scene, a script, ... holds, how it looks or
// sounds, and who uses it (D-329).

#include "InspectorFields.h"
#include "InspectorPanel.h"

#include "HierarchyPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/References.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include "ayana/assets/MapFile.h"
#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Files.h>
#include <ayana/render/Font.h>
#include <ayana/scene/Animation2D.h>
#include <ayana/scene/Localization.h>
#include <ayana/scene/SceneFile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace ayana::editor {

using namespace inspector;
using assets::AssetType;

namespace {

constexpr usize kBuckets = 160; // of a waveform
constexpr usize kShownLines = 60;

std::string fileSize(u64 bytes) {
    if (bytes < 1024) return std::format("{} bytes", bytes);
    const double kb = static_cast<double>(bytes) / 1024.0;
    return kb < 1024.0 ? std::format("{:.1f} KB", kb) : std::format("{:.1f} MB", kb / 1024.0);
}

std::string duration(float seconds) {
    if (seconds < 60.0f) return std::format("{:.2f} s", seconds);
    const int whole = static_cast<int>(std::lround(seconds));
    return std::format("{}:{:02}", whole / 60, whole % 60);
}

std::string counted(usize n, std::string_view one) { return std::format("{} {}{}", n, one, n == 1 ? "" : "s"); }

const char* kindName(const assets::AssetInfo& a) {
    switch (a.type) {
    case AssetType::Script: return a.extension == "cs" ? "C# script" : a.extension == "lua" || a.extension == "luau" ? "Lua script" : "C++ source";
    case AssetType::Audio: return "Sound";
    case AssetType::Ui: return "UI document";
    case AssetType::Animation: return "Animation clip";
    case AssetType::Strings: return "Translated texts";
    case AssetType::Data: return "Data";
    case AssetType::NavMesh: return "Navigation mesh";
    case AssetType::Font: return "Font";
    case AssetType::Scene: return "Scene";
    case AssetType::Prefab: return a.extension == "json" ? "Spine character" : a.extension == "ldtk" ? "LDtk map" : assets::isMapFile(a.extension) ? "Tiled map" : "Prefab";
    case AssetType::Shader: return "Shader";
    case AssetType::Animator: return "Animator";
    case AssetType::Timeline: return "Timeline";
    case AssetType::Behavior: return "Behavior";
    case AssetType::Flow: return "Flow graph";
    case AssetType::Terrain: return "Terrain";
    case AssetType::Sky: return "Sky picture";
    default: return "File";
    }
}

} // namespace

void InspectorPanel::readFacts(EditorContext& ctx, const assets::AssetInfo& a) {
    m_facts = {.path = a.path, .revision = a.revision};
    AssetFacts& f = m_facts;
    const std::filesystem::path file = ctx.assets->absolutePath(a.path);
    const auto row = [&](const char* label, std::string value) { f.rows.emplace_back(label, std::move(value)); };
    row("Kind", kindName(a));
    row("Size", fileSize(a.size));
    switch (a.type) {
    case AssetType::Audio:
        f.sound = std::async(std::launch::async, [file] { return audio::describeAudio(file, kBuckets); });
        break;
    case AssetType::Font: {
        const render::FontFileInfo info = render::describeFontFile(file);
        if (info.faces.empty()) break;
        row("Family", info.faces.front().family);
        row("Style", info.faces.front().style);
        row("Format", render::toString(info.format));
        if (info.faces.size() > 1) row("Fonts inside", std::to_string(info.faces.size()));
        row("Widths", info.faces.front().monospace ? "All the same" : "By letter");
        break;
    }
    case AssetType::Scene:
    case AssetType::Prefab:
    case AssetType::Ui: {
        std::string error;
        const auto s = scene::loadSceneFile(file, &error, ctx.assets, nullptr, ctx.prefabs);
        if (!s) {
            f.problem = error;
            break;
        }
        usize scripts = 0;
        for (const scene::EntityId e : s->all())
            if (const auto* list = s->get<scene::Scripts>(e)) scripts += list->entries.size();
        row("Objects", std::to_string(s->size()));
        row("Scripts", std::to_string(scripts));
        break;
    }
    case AssetType::Animation:
    case AssetType::Animator: {
        const std::string text = readTextFile(file).value_or("");
        std::vector<std::string> errors;
        if (a.type == AssetType::Animation) {
            const scene::AnimationClip2D clip = scene::parseClip(text, errors);
            row("Frames", std::to_string(clip.frames.size()));
            row("Speed", std::format("{:g} frames a second", clip.fps));
            row("Length", duration(static_cast<float>(clip.frames.size()) / std::max(clip.fps, 0.01f)));
            row("Repeats", clip.loop ? "Yes" : "No");
            if (!clip.texture.empty()) row("Texture", clip.texture);
        } else {
            const scene::AnimatorController2D animator = scene::parseAnimator(text, errors);
            row("States", std::to_string(animator.states.size()));
            row("Parameters", std::to_string(animator.params.size()));
            row("Transitions", std::to_string(animator.transitions.size()));
        }
        if (!errors.empty()) f.problem = errors.front();
        break;
    }
    case AssetType::Script:
    case AssetType::Shader:
    case AssetType::Data:
    case AssetType::Strings: {
        const std::string text = readTextFile(file).value_or("");
        if (a.type == AssetType::Strings) {
            std::vector<std::string> errors;
            row("Texts", std::to_string(scene::parseStrings(text, errors).size()));
            if (!errors.empty()) f.problem = errors.front();
        }
        const auto lines = static_cast<usize>(std::ranges::count(text, '\n')) + (text.empty() || text.back() == '\n' ? 0 : 1);
        row("Lines", std::to_string(lines));
        usize at = 0;
        for (usize n = 0; n < kShownLines && at < text.size(); ++n) {
            const usize end = text.find('\n', at);
            at = end == std::string::npos ? text.size() : end + 1;
        }
        f.text = text.substr(0, at);
        std::erase(f.text, '\r');
        f.more = lines > kShownLines ? lines - kShownLines : 0;
        break;
    }
    default: break;
    }
}

void InspectorPanel::drawAssetInfo(EditorContext& ctx, const assets::AssetInfo& a) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (m_facts.path != a.path || m_facts.revision != a.revision) readFacts(ctx, a);
    AssetFacts& f = m_facts;
    if (f.sound.valid() && f.sound.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        if (std::optional<audio::AudioDescription> d = f.sound.get()) {
            f.rows.emplace_back("Length", duration(d->seconds));
            f.rows.emplace_back("Channels", d->channels == 1 ? "Mono" : d->channels == 2 ? "Stereo" : std::to_string(d->channels));
            f.rows.emplace_back("Sample rate", std::format("{:g} kHz", static_cast<double>(d->sampleRate) / 1000.0));
            f.peaks = std::move(d->peaks);
            f.seconds = d->seconds;
        } else {
            f.problem = "This sound can't be read.";
        }
    }
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // --- How it looks or sounds ---
    if (a.type == AssetType::Audio) {
        const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + width, p.y + 84.0f};
        const bool playing = ctx.previewing == a.path;
        if (ImGui::InvisibleButton("##wave", {width, q.y - p.y}) && ctx.playPreview) ctx.playPreview(a.path);
        ui::debugRect("asset.wave");
        dl->AddRectFilled(p, q, c.bgInput.u32(), m.radiusButton);
        const float mid = (p.y + q.y) * 0.5f, step = (width - 16.0f) / static_cast<float>(kBuckets);
        for (usize i = 0; i < f.peaks.size(); ++i) {
            const float x = p.x + 8.0f + static_cast<float>(i) * step, h = std::max(1.0f, f.peaks[i] * 34.0f);
            dl->AddRectFilled({x, mid - h}, {x + std::max(step - 1.0f, 1.0f), mid + h}, (playing ? c.accent : c.kindAudio).u32());
        }
        ImGui::Dummy({0.0f, 2.0f});
        if (ui::secondaryButton("##play", playing ? icons::kSquare : icons::kPlay, playing ? "Stop" : "Play", {width, m.inputHeight}) && ctx.playPreview)
            ctx.playPreview(a.path);
        ui::debugRect("asset.play");
    } else if (a.type == AssetType::Font) {
        ImFont* font = ctx.fontPreview ? ctx.fontPreview(a.path) : nullptr;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        constexpr std::pair<float, const char*> kSamples[] = {{30.0f, "Aa Bb Cc 123"}, {18.0f, "Sphinx of black quartz"}, {13.0f, "abcdefghijklmnopqrstuvwxyz .,;:!?"}};
        const ImVec2 q{p.x + width, p.y + 104.0f};
        dl->AddRectFilled(p, q, c.bgInput.u32(), m.radiusButton);
        dl->PushClipRect(p, {q.x - 8.0f, q.y}, true);
        float y = p.y + 8.0f;
        if (font)
            for (const auto& [size, sample] : kSamples) {
                ui::drawText(dl, font, size, {p.x + 12.0f, y}, c.textPrimary.u32(), sample);
                y += size + 10.0f;
            }
        dl->PopClipRect();
        ImGui::Dummy({width, q.y - p.y});
    }
    if (!f.problem.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ui::text(f.problem, fonts().regular, m.fontUi, c.statusError.u32());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy({0.0f, 4.0f});
    for (const auto& [label, value] : f.rows) readonlyRow(label, nullptr, value.c_str());

    // --- Who uses it, and opening it ---
    if (ImGui::GetTime() - f.countedAt > 0.5) { // looks through the whole scene
        f.usedBy = ctx.scene ? objectsUsing(*ctx.scene, a.path).size() : 0;
        f.countedAt = ImGui::GetTime();
    }
    readonlyRow("In this scene", nullptr, f.usedBy ? std::format("Used by {}", counted(f.usedBy, "object")).c_str() : "Not used");
    ImGui::Dummy({0.0f, 6.0f});
    const bool opens = a.type != AssetType::Audio && a.type != AssetType::NavMesh;
    const float half = opens && f.usedBy ? (width - 8.0f) * 0.5f : width;
    if (opens) {
        if (ui::secondaryButton("##open", icons::kExternalLink, a.type == AssetType::Animation || a.type == AssetType::Animator || a.type == AssetType::Timeline || a.type == AssetType::Behavior || a.type == AssetType::Flow ? "Edit" : "Open", {half, m.inputHeight}) && ctx.openAsset)
            ctx.openAsset(a.path);
        ui::debugRect("asset.open");
        if (f.usedBy) ImGui::SameLine(0.0f, 8.0f);
    }
    if (f.usedBy && ui::secondaryButton("##users", icons::kPointer, "Select Users", {half, m.inputHeight}))
        selectReferences(ctx, objectsUsing(*ctx.scene, a.path), a.name);

    // --- The first lines of a text file ---
    if (!f.text.empty()) {
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.u32());
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
        ImGui::BeginChild("##text", {width, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::PushFont(fonts().mono, m.fontCaption);
        ImGui::PushStyleColor(ImGuiCol_Text, c.textSecondary.u32());
        ImGui::TextUnformatted(f.text.data(), f.text.data() + f.text.size());
        if (f.more) ImGui::TextDisabled("... %s more", counted(f.more, "line").c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }
}

} // namespace ayana::editor
