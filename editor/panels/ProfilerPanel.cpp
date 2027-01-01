#include "ProfilerPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/ProfilerData.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace ayana::editor {

namespace {

constexpr float kStatsHeight = 20.0f;
constexpr float kTableRow = 22.0f;
constexpr double kBudgetMs = 1000.0 / 60.0;
constexpr double kTallestMs = 50.0; // a longer frame's bar is cut off here, so one hitch doesn't flatten the rest

struct Series {
    ProfileGroup group;
    const char* name;
    Color color;
};

// Bottom to top. Waiting for the display isn't work, so it isn't in the bars.
std::array<Series, 4> series() {
    const ThemeColors& c = colors();
    return {{{ProfileGroup::Game, "Game logic", c.chartGame},
             {ProfileGroup::Physics, "Physics", c.chartPhysics},
             {ProfileGroup::Render, "Render", c.chartRender},
             {ProfileGroup::Other, "Editor", c.chartOther}}};
}

double groupMs(const ProfilerData::Frame& f, ProfileGroup g) { return f.cpu.groupMs[static_cast<usize>(g)]; }

std::string megabytes(u64 bytes) { return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0)); }

struct Row {
    std::string name;
    float indent = 0.0f;
    std::string a, b;    // two right-aligned numbers
    float bWidth = 34.0f;
    double share = 0.0;  // of the whole, 0 to 1: a bar behind the row
    Color color{};       // the bar's
    int fold = -1;       // 0 closed, 1 open, -1 nothing inside
};

constexpr float kFold = 14.0f; // where the chevrons are

// One table row. True when it's clicked.
bool row(const Row& r) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const bool pressed = ImGui::InvisibleButton("##row", {std::max(1.0f, w), kTableRow});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + w, p.y + kTableRow};
    ui::rowBackground(dl, p, q, false, hovered);
    if (r.share >= 0.005) {
        const float bar = std::max(1.0f, static_cast<float>(std::min(1.0, r.share)) * w);
        dl->AddRectFilled({p.x, q.y - 2.0f}, {p.x + bar, q.y}, r.color.u32(), 1.0f);
    }
    const auto y = [&](ImFont* f, float size) { return IM_ROUND(p.y + (kTableRow - ui::textSize(f, size, "0").y) * 0.5f) - 1.0f; };
    const auto right = [&](const std::string& number, float x, ImU32 color) {
        ui::drawText(dl, fonts().mono, m.fontMono, {IM_ROUND(x - ui::textSize(fonts().mono, m.fontMono, number).x), y(fonts().mono, m.fontMono)}, color, number);
    };
    if (r.fold >= 0) ui::rowChevron(dl, {p.x + r.indent + kFold * 0.5f, p.y + kTableRow * 0.5f}, r.fold == 1);
    dl->PushClipRect(p, {p.x + w - r.bWidth - (r.a.empty() ? 0.0f : 52.0f), q.y}, true);
    ui::drawText(dl, fonts().regular, m.fontUi, {p.x + r.indent + kFold, y(fonts().regular, m.fontUi)}, c.textPrimary.u32(), r.name);
    dl->PopClipRect();
    if (!r.a.empty()) right(r.a, p.x + w - r.bWidth - 4.0f, c.textPrimary.u32());
    if (!r.b.empty()) right(r.b, p.x + w - 4.0f, c.textSecondary.u32());
    return pressed;
}

// The table's heading. True when the first number's title is clicked.
bool head(const std::string& name, const std::string& a, const std::string& b, float bWidth, bool sorted, const char* tip) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = IM_ROUND(p.y + (kTableRow - ui::textSize(fonts().semibold, m.fontCaption, "0").y) * 0.5f);
    const auto right = [&](const std::string& t, float x, ImU32 color) {
        ui::drawText(dl, fonts().semibold, m.fontCaption, {IM_ROUND(x - ui::textSize(fonts().semibold, m.fontCaption, t).x), y}, color, t);
    };
    ui::drawText(dl, fonts().semibold, m.fontCaption, {p.x, y}, c.textSecondary.u32(), name);
    bool pressed = false, hovered = false;
    if (tip) {
        ImGui::SetCursorScreenPos({p.x + w - bWidth - 52.0f, p.y});
        pressed = ImGui::InvisibleButton("##sort", {52.0f, kTableRow});
        hovered = ImGui::IsItemHovered();
        ui::debugRect("profiler/sort");
        if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip);
        ImGui::SetCursorScreenPos(p);
    }
    ImGui::Dummy({w, kTableRow});
    right(a, p.x + w - bWidth - 4.0f, sorted ? c.accentText.u32() : hovered ? c.textPrimary.u32() : c.textSecondary.u32());
    right(b, p.x + w - 4.0f, c.textSecondary.u32());
    dl->AddLine({p.x, p.y + kTableRow - 0.5f}, {p.x + w, p.y + kTableRow - 0.5f}, c.borderPanel.u32());
    return pressed;
}

void note(const char* text) { ui::text(text, fonts().regular, metrics().fontUi, colors().textMuted.u32()); }

} // namespace

ProfilerPanel::ProfilerPanel() : Panel("Profiler", "Profiler", icons::kGauge) {}

double ProfilerPanel::total(const ProfilerData::Frame& f) const { return view == kGpu ? (f.gpu ? f.gpu->totalMs : 0.0) : f.cpu.busyMs(); }

// The chosen frame, or the newest; for the GPU the newest it has finished.
const ProfilerData::Frame* ProfilerPanel::shown(const ProfilerData& data) const {
    const ProfilerData::Frame* f = nullptr;
    for (const ProfilerData::Frame& x : data.frames)
        if (m_selected != 0 ? x.cpu.number == m_selected : (view != kGpu || x.gpu)) f = &x;
    return f;
}

void ProfilerPanel::step(ProfilerData& data, int by) {
    const ProfilerData::Frame* f = shown(data);
    if (!f) return;
    const int last = static_cast<int>(data.frames.size()) - 1;
    int at = last;
    for (int i = 0; i <= last; ++i)
        if (&data.frames[static_cast<usize>(i)] == f) at = i;
    m_selected = data.frames[static_cast<usize>(std::clamp(at + by, 0, last))].cpu.number;
    data.record = false;
}

void ProfilerPanel::drawToolbar(ProfilerData& data) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = m.inputHeight;
    static constexpr const char* kViews[] = {"CPU", "GPU", "Memory"};
    ui::segmented("##view", kViews, view, h, 54.0f, m.fontCaption);
    const float left = ImGui::GetItemRectMax().x;
    if (view != kMemory) { // at the right: the frame, a step back and one on, and Record
        const char* label = data.record ? "Recording" : "Record";
        const float bw = ui::textSize(fonts().medium, m.fontCaption, "Recording").x + 34.0f; // the same for both
        const ImVec2 b{p.x + w - bw, p.y}, e{p.x + w, p.y + h};
        ImGui::SetCursorScreenPos(b);
        if (ImGui::InvisibleButton("##record", {bw, h})) {
            data.record = !data.record;
            if (data.record) m_selected = 0;
        }
        const bool hovered = ImGui::IsItemHovered();
        ui::debugRect("profiler/record");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(b, e, hovered ? c.bgHover.u32() : c.bgRaised.u32(), m.radiusInput);
        dl->AddRect(b, e, c.borderControl.u32(), m.radiusInput);
        dl->AddCircleFilled({b.x + 14.0f, b.y + h * 0.5f}, 4.0f, data.record ? c.statusError.u32() : c.textFaint.u32());
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, label);
        ui::drawText(dl, fonts().medium, m.fontCaption, {b.x + 24.0f, IM_ROUND(b.y + (h - ts.y) * 0.5f)}, c.textPrimary.u32(), label);
        if (hovered && !ui::anyPopupOpen())
            ImGui::SetTooltip("%s", data.record ? "Recording while this panel is shown. Click to keep these frames." : "Record again");
        const ProfilerData::Frame* f = shown(data);
        const std::string name = f ? std::format("Frame {}", f->cpu.number) : std::string("No frame");
        const float nameW = ui::textSize(fonts().mono, m.fontMono, "Frame 00000").x;
        const float need = nameW + 2.0f * h + 8.0f;
        if (b.x - left > need + 16.0f) {
            float x = b.x - 8.0f - need;
            ImGui::SetCursorScreenPos({x, p.y});
            if (ui::iconButton("##back", icons::kChevronLeft, h, "The frame before (Left)")) step(data, -1);
            ui::debugRect("profiler/back");
            x += h + 4.0f;
            const ImVec2 ns = ui::textSize(fonts().mono, m.fontMono, name);
            ui::drawText(dl, fonts().mono, m.fontMono, {IM_ROUND(x + (nameW - ns.x) * 0.5f), IM_ROUND(p.y + (h - ns.y) * 0.5f)}, c.textPrimary.u32(), name);
            ImGui::SetCursorScreenPos({x + nameW + 4.0f, p.y});
            if (ui::iconButton("##on", icons::kChevronRight, h, "The frame after (Right)")) step(data, 1);
            ui::debugRect("profiler/on");
        }
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
}

// One line: what each color is with the frame's time in it, and at the right how the kept frames did.
void ProfilerPanel::drawStats(const ProfilerData& data) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ProfilerData::Frame* f = shown(data);
    double sum = 0.0, worst = 0.0;
    int counted = 0;
    for (const ProfilerData::Frame& x : data.frames)
        if (view != kGpu || x.gpu) {
            sum += total(x);
            worst = std::max(worst, total(x));
            ++counted;
        }
    const auto width = [&](std::string_view name, const std::string& number) {
        return ui::textSize(fonts().regular, m.fontCaption, name).x + 5.0f + ui::textSize(fonts().mono, m.fontCaption, number).x;
    };
    const auto put = [&](float x, std::string_view name, const std::string& number) {
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontCaption, name), ns = ui::textSize(fonts().mono, m.fontCaption, number);
        ui::drawText(dl, fonts().regular, m.fontCaption, {x, IM_ROUND(p.y + (kStatsHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), name);
        ui::drawText(dl, fonts().mono, m.fontCaption, {x + ts.x + 5.0f, IM_ROUND(p.y + (kStatsHeight - ns.y) * 0.5f)}, c.textPrimary.u32(), number);
    };
    float x = p.x;
    const auto swatch = [&](const char* name, Color color, double ms) {
        const std::string number = f ? std::format("{:.2f}", ms) : std::string("-");
        const float cy = p.y + kStatsHeight * 0.5f, all = 14.0f + width(name, number);
        if (x + all > p.x + w) return;
        dl->AddRectFilled({x, cy - 4.5f}, {x + 9.0f, cy + 4.5f}, color.u32(), 2.0f);
        put(x + 14.0f, name, number);
        x += all + 14.0f;
    };
    if (view == kGpu) swatch("GPU", c.chartRender, f ? total(*f) : 0.0);
    else
        for (const Series& s : series()) swatch(s.name, s.color, f ? groupMs(*f, s.group) : 0.0);
    if (counted > 0) {
        const std::string average = std::format("{:.2f} ms", sum / counted), most = std::format("{:.2f} ms", worst);
        const float aw = width("Average", average), mw = width("Worst", most);
        if (x + aw + 14.0f + mw <= p.x + w) {
            put(p.x + w - mw - 14.0f - aw, "Average", average);
            put(p.x + w - mw, "Worst", most);
        }
    }
    ImGui::Dummy({w, kStatsHeight});
}

void ProfilerPanel::drawChart(ProfilerData& data, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool gpu = view == kGpu;
    double most = 0.0;
    for (const ProfilerData::Frame& f : data.frames) most = std::max(most, total(f));
    const double top = std::clamp(most * 1.05, kBudgetMs * 1.2, kTallestMs);
    const ImVec2 a = p;
    const ImVec2 b{p.x + size.x, p.y + size.y};
    const float scale = (b.y - a.y) / static_cast<float>(top);
    const float slot = size.x / static_cast<float>(ProfilerData::kFrames);
    const float gap = slot >= 6.0f ? 2.0f : 1.0f;
    dl->AddRectFilled(a, b, c.bgInput.u32(), m.radiusInput);
    const ProfilerData::Frame* chosen = shown(data);

    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton("##chart", {size.x, std::max(1.0f, b.y - a.y)});
    ui::debugRect("profiler/chart");
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();
    const usize empty = ProfilerData::kFrames - std::min(data.frames.size(), ProfilerData::kFrames); // the newest is at the right
    int under = hovered ? static_cast<int>((ImGui::GetIO().MousePos.x - a.x) / slot) - static_cast<int>(empty) : -1;
    if (under >= static_cast<int>(data.frames.size())) under = -1;

    for (usize i = 0; i < data.frames.size(); ++i) {
        const ProfilerData::Frame& f = data.frames[i];
        const float x0 = a.x + slot * static_cast<float>(i + empty);
        const float x1 = x0 + slot - gap;
        float y = b.y;
        const auto segment = [&](double ms, Color color) {
            const float h = static_cast<float>(ms) * scale;
            if (h < 0.25f || y <= a.y) return;
            const float yt = std::max(a.y, y - h);
            dl->AddRectFilled({x0, yt}, {x1, h > 3.0f ? y - 1.0f : y}, color.u32()); // a line of surface between the colors
            y = yt;
        };
        if (gpu) segment(total(f), c.chartRender);
        else
            for (const Series& s : series()) segment(groupMs(f, s.group), s.color);
        if (static_cast<int>(i) == under || (m_selected != 0 && &f == chosen))
            dl->AddRect({x0 - 1.0f, a.y}, {x1 + 1.0f, b.y}, m_selected == f.cpu.number ? c.textPrimary.u32() : c.textFaint.u32());
    }
    dl->AddLine({a.x, b.y}, {b.x, b.y}, c.borderControl.u32());
    const float by = IM_ROUND(b.y - static_cast<float>(kBudgetMs) * scale) + 0.5f;
    const std::string budget = size.x > 220.0f ? "16.6 ms · 60 fps" : "16.6 ms";
    const ImVec2 bs = ui::textSize(fonts().mono, m.fontCaption, budget);
    for (float x = a.x; x < b.x - bs.x - 6.0f; x += 7.0f) dl->AddLine({x, by}, {std::min(x + 4.0f, b.x), by}, c.textFaint.u32());
    ui::drawText(dl, fonts().mono, m.fontCaption, {b.x - bs.x, IM_ROUND(std::max(a.y, by - bs.y * 0.5f))}, c.textMuted.u32(), budget);

    if (under < 0) return;
    const ProfilerData::Frame& f = data.frames[static_cast<usize>(under)];
    if (clicked) {
        m_selected = f.cpu.number;
        data.record = false;
    }
    if (ui::anyPopupOpen()) return;
    std::string tip = std::format("Frame {}: {:.2f} ms", f.cpu.number, total(f));
    if (gpu && !f.gpu) tip = std::format("Frame {}: not measured", f.cpu.number);
    if (!gpu) {
        for (const Series& s : series()) tip += std::format("\n{}  {:.2f}", s.name, groupMs(f, s.group));
        tip += std::format("\nWaiting  {:.2f} (not in the bar)", groupMs(f, ProfileGroup::Wait));
    }
    ImGui::SetTooltip("%s", tip.c_str());
}

void ProfilerPanel::drawFrameTable(const ProfilerData& data, bool gpuSupported) {
    const bool gpu = view == kGpu;
    if (gpu && !gpuSupported) {
        note("This GPU can't time render passes.");
        return;
    }
    const ProfilerData::Frame* f = shown(data);
    if (!f || (gpu && !f->gpu)) {
        note(f ? "The GPU's times for this frame weren't recorded." : "Nothing recorded yet.");
        return;
    }
    const ThemeColors& c = colors();
    constexpr float kPercent = 40.0f;
    double all = gpu ? 0.0 : f->cpu.ms; // what 100% is: passes can overlap on the GPU, so there it's their sum
    if (gpu)
        for (const rhi::GpuPassTime& t : f->gpu->passes) all += t.ms;
    if (head(gpu ? "Render pass" : "Main thread", "ms", "%", kPercent, m_sorted, m_sorted ? "In the order they ran" : "The slowest first")) m_sorted = !m_sorted;
    const auto add = [&](const std::string& name, double ms, float indent, Color color, int fold) {
        const double share = all > 0.0 ? ms / all : 0.0;
        return row({name, indent, std::format("{:.2f}", ms), std::format("{:.0f}", share * 100.0), kPercent, share, color, fold});
    };
    if (gpu) {
        struct Pass {
            std::string name;
            double ms = 0.0;
            int count = 0;
        };
        std::vector<Pass> passes; // the same pass more than once (bloom's steps, two views) is one row
        for (const rhi::GpuPassTime& t : f->gpu->passes) {
            auto at = std::find_if(passes.begin(), passes.end(), [&](const Pass& x) { return x.name == t.name; });
            if (at == passes.end()) at = passes.insert(passes.end(), {.name = t.name});
            at->ms += t.ms;
            ++at->count;
        }
        if (data.gameSize3D > 0.0f) note(std::format("To hold its Target FPS, the game's 3D is drawn at {:.0f}% of its size.", data.gameSize3D * 100.0f).c_str());
        if (m_sorted) std::ranges::stable_sort(passes, std::ranges::greater{}, &Pass::ms);
        for (const Pass& x : passes) {
            ImGui::PushID(x.name.c_str());
            add(x.count > 1 ? std::format("{} ×{}", x.name, x.count) : x.name, x.ms, 0.0f, c.chartRender, -1);
            ImGui::PopID();
        }
        if (all > f->gpu->totalMs * 1.01) {
            ImGui::Dummy({0.0f, 4.0f});
            note(std::format("They overlap: start to end is {:.2f} ms.", f->gpu->totalMs).c_str());
        }
        return;
    }
    // The scopes as a tree: a click folds what's inside one. What took no time isn't listed.
    const std::vector<ProfileEntry>& entries = f->cpu.entries;
    const auto endOf = [&](usize i) {
        usize e = i + 1;
        while (e < entries.size() && entries[e].depth > entries[i].depth) ++e;
        return e;
    };
    const auto color = [&](ProfileGroup g) {
        for (const Series& s : series())
            if (s.group == g) return s.color;
        return c.textFaint; // waiting
    };
    int hidden = 0;
    const auto list = [&](const auto& self, usize from, usize to, const std::string& path) -> void {
        std::vector<usize> here;
        for (usize i = from; i < to; i = endOf(i)) {
            if (entries[i].ms < 0.005) ++hidden;
            else here.push_back(i);
        }
        if (m_sorted) std::ranges::stable_sort(here, std::ranges::greater{}, [&](usize i) { return entries[i].ms; });
        for (const usize i : here) {
            const ProfileEntry& e = entries[i];
            const std::string key = path + '/' + e.name;
            const usize end = endOf(i);
            const bool inside = end > i + 1, open = inside && !m_closed.contains(key);
            ImGui::PushID(key.c_str());
            const bool pressed = add(e.calls > 1 ? std::format("{} ×{}", e.name, e.calls) : e.name, e.ms, 14.0f * static_cast<float>(e.depth),
                                     color(e.group), inside ? (open ? 1 : 0) : -1);
            ImGui::PopID();
            if (pressed && inside) {
                if (open) m_closed.insert(key);
                else m_closed.erase(key);
            }
            if (open) self(self, i + 1, end, key);
        }
    };
    list(list, 0, entries.size(), "");
    if (hidden > 0) {
        ImGui::Dummy({0.0f, 4.0f});
        note(std::format("{} more under 0.01 ms", hidden).c_str());
    }
}

void ProfilerPanel::drawMemory(const ProfilerData& data) {
    constexpr float kSize = 84.0f;
    const ThemeColors& c = colors();
    const rhi::GpuMemory& g = data.gpuMemory;
    head("GPU memory", "Count", "Size", kSize, false, nullptr);
    const auto add = [&](const char* name, float indent, const std::string& count, u64 bytes, u64 of, Color color) {
        ImGui::PushID(name);
        row({name, indent, count.empty() ? " " : count, megabytes(bytes), kSize, of ? static_cast<double>(bytes) / static_cast<double>(of) : 0.0, color});
        ImGui::PopID();
    };
    add("In use", 0.0f, "", g.heapBytes, g.budgetBytes, c.chartRender); // the bar: of what the system lets it use
    add("Textures", 14.0f, std::to_string(g.textures), g.textureBytes, g.heapBytes, c.chartGame);
    add("Buffers", 14.0f, std::to_string(g.buffers), g.bufferBytes, g.heapBytes, c.chartPhysics);
    const u64 known = g.textureBytes + g.bufferBytes;
    add("Window, pools and the rest", 14.0f, "", g.heapBytes > known ? g.heapBytes - known : 0, g.heapBytes, c.chartOther);
    if (g.budgetBytes != 0) add("The system's limit", 0.0f, "", g.budgetBytes, 0, c.chartOther);
    ImGui::Dummy({0.0f, 8.0f});
    head("Main memory", "", "Size", kSize, false, nullptr);
    add("The whole editor", 0.0f, "", data.processMemory, 0, c.chartOther);
}

void ProfilerPanel::draw(EditorContext& ctx) {
    ProfilerData& data = *ctx.profiler;
    data.visible = true;
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::GetIO().WantTextInput && view != kMemory) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(data, -1);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(data, 1);
    }
    drawToolbar(data);
    if (view == kMemory) {
        ImGui::BeginChild("##memory");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
        drawMemory(data);
        ImGui::PopStyleVar();
        ImGui::EndChild();
        return;
    }
    drawStats(data);
    // The chart beside the table, or above it in a narrow, tall panel.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool beside = avail.x >= 520.0f || avail.x > avail.y * 1.4f;
    const ImVec2 chart = beside ? ImVec2{std::floor(avail.x * (avail.x >= 520.0f ? 0.56f : 0.48f)), avail.y - 2.0f}
                                : ImVec2{avail.x, std::clamp(avail.y * 0.45f, 60.0f, 160.0f)};
    const ImVec2 p = ImGui::GetCursorScreenPos();
    drawChart(data, chart);
    ImGui::SetCursorScreenPos(beside ? ImVec2{p.x + chart.x + 12.0f, p.y} : ImVec2{p.x, p.y + chart.y + 6.0f});
    ImGui::BeginChild("##table");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    drawFrameTable(data, ctx.device->timingsSupported());
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

} // namespace ayana::editor
