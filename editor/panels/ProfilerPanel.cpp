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

constexpr float kBarHeight = 24.0f; // the view switch, the legend and Record
constexpr float kTableRow = 20.0f;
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

// One table row: the name at its indent, then up to two right-aligned numbers.
void row(const std::string& name, float indent, const std::string& a, const std::string& b, float bWidth, bool heading) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy({w, kTableRow});
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* text = heading ? fonts().semibold : fonts().regular;
    ImFont* number = heading ? fonts().semibold : fonts().mono;
    const float fs = heading ? m.fontCaption : m.fontUi;
    const float ns = heading ? m.fontCaption : m.fontMono;
    const ImU32 ink = heading ? c.textFaint.u32() : c.textPrimary.u32();
    const auto y = [&](ImFont* f, float size) { return IM_ROUND(p.y + (kTableRow - ui::textSize(f, size, "0").y) * 0.5f); };
    const auto right = [&](const std::string& s, float x, ImU32 color) {
        ui::drawText(dl, number, ns, {IM_ROUND(x - ui::textSize(number, ns, s).x), y(number, ns)}, color, s);
    };
    const float aWidth = a.empty() ? 0.0f : 52.0f;
    const float numbers = p.x + w - bWidth - aWidth;
    dl->PushClipRect(p, {numbers, p.y + kTableRow}, true);
    ui::drawText(dl, text, fs, {p.x + indent, y(text, fs)}, ink, name);
    dl->PopClipRect();
    if (!a.empty()) right(a, p.x + w - bWidth - 4.0f, ink);
    if (!b.empty()) right(b, p.x + w - 4.0f, heading ? ink : c.textSecondary.u32());
    dl->AddLine({p.x, p.y + kTableRow - 0.5f}, {p.x + w, p.y + kTableRow - 0.5f}, c.borderPanel.u32());
}

void note(const char* text) { ui::text(text, fonts().regular, metrics().fontUi, colors().textMuted.u32()); }

} // namespace

ProfilerPanel::ProfilerPanel() : Panel("Profiler", "Profiler", icons::kGauge) {}

void ProfilerPanel::drawToolbar(ProfilerData& data) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    static constexpr const char* kViews[] = {"CPU", "GPU", "Memory"};
    ui::segmented("##view", kViews, view, kBarHeight, 54.0f, m.fontCaption);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float end = p.x + w;
    if (view != kMemory) { // Record, at the right
        const char* label = data.record ? "Recording" : "Record";
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, label);
        const float bw = ts.x + 28.0f;
        const ImVec2 b{end - bw, p.y};
        ImGui::SetCursorScreenPos(b);
        if (ImGui::InvisibleButton("##record", {bw, kBarHeight})) {
            data.record = !data.record;
            if (data.record) m_selected = 0;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) dl->AddRectFilled(b, {b.x + bw, b.y + kBarHeight}, c.bgHover.u32(), m.radiusChip);
        dl->AddCircleFilled({b.x + 12.0f, b.y + kBarHeight * 0.5f}, 4.0f, data.record ? c.statusError.u32() : c.textFaint.u32());
        ui::drawText(dl, fonts().medium, m.fontCaption, {b.x + 21.0f, IM_ROUND(b.y + (kBarHeight - ts.y) * 0.5f)},
                     c.textSecondary.u32(), label);
        if (hovered && !ui::anyPopupOpen())
            ImGui::SetTooltip("%s", data.record ? "Recording while this panel is shown. Click to keep these frames." : "Record again");
        ui::debugRect("profiler/record");
        end = b.x - 8.0f;
    }
    if (view == kCpu) { // the legend: on this line when it fits, else on its own
        float need = 0.0f;
        for (const Series& s : series()) need += 9.0f + 5.0f + ui::textSize(fonts().regular, m.fontCaption, s.name).x + 12.0f;
        float x = end - need, y = p.y;
        if (x < p.x + 54.0f * 3.0f + 14.0f) {
            x = p.x;
            y += kBarHeight + 2.0f;
        }
        for (const Series& s : series()) {
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontCaption, s.name);
            const float cy = y + kBarHeight * 0.5f;
            dl->AddRectFilled({x, cy - 4.5f}, {x + 9.0f, cy + 4.5f}, s.color.u32(), 2.0f);
            ui::drawText(dl, fonts().regular, m.fontCaption, {x + 14.0f, IM_ROUND(cy - ts.y * 0.5f)}, c.textSecondary.u32(), s.name);
            x += 14.0f + ts.x + 12.0f;
        }
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({w, y - p.y + kBarHeight});
    } else {
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({w, kBarHeight});
    }
}

void ProfilerPanel::drawChart(ProfilerData& data, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = fonts().mono;
    const float fs = m.fontCaption;
    const float captionH = ui::textSize(font, fs, "0").y + 4.0f;
    const bool gpu = view == kGpu;
    const std::string caption = gpu ? "GPU time (ms)" : "Frame time (ms)";
    const std::string longCaption = caption + std::format(" · last {} frames", ProfilerData::kFrames);
    const std::string budget = "16.6 ms (60 fps)";
    const float budgetW = ui::textSize(font, fs, budget).x;
    const bool roomy = ui::textSize(font, fs, longCaption).x + budgetW + 12.0f <= size.x;
    ui::drawText(dl, font, fs, p, c.textMuted.u32(), roomy ? longCaption : caption);
    ui::drawText(dl, font, fs, {p.x + size.x - budgetW, p.y}, c.textMuted.u32(), budget);

    const auto total = [&](const ProfilerData::Frame& f) { return gpu ? (f.gpu ? f.gpu->totalMs : 0.0) : f.cpu.busyMs(); };
    double most = 0.0;
    for (const ProfilerData::Frame& f : data.frames) most = std::max(most, total(f));
    const double top = std::clamp(most * 1.05, kBudgetMs * 1.2, kTallestMs);
    const ImVec2 a{p.x, p.y + captionH};
    const ImVec2 b{p.x + size.x, p.y + size.y};
    const float scale = (b.y - a.y) / static_cast<float>(top);
    const float slot = size.x / static_cast<float>(ProfilerData::kFrames);
    const float gap = slot >= 6.0f ? 2.0f : 1.0f;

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
        if (static_cast<int>(i) == under || (m_selected != 0 && f.cpu.number == m_selected))
            dl->AddRect({x0 - 1.0f, a.y}, {x1 + 1.0f, b.y}, m_selected == f.cpu.number ? c.textPrimary.u32() : c.textFaint.u32());
    }
    dl->AddLine({a.x, b.y}, {b.x, b.y}, c.borderControl.u32());
    const float by = IM_ROUND(b.y - static_cast<float>(kBudgetMs) * scale) + 0.5f;
    for (float x = a.x; x < b.x; x += 7.0f) dl->AddLine({x, by}, {std::min(x + 4.0f, b.x), by}, c.textFaint.u32());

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
    // The chosen frame, or the newest; for the GPU the newest it has finished.
    const ProfilerData::Frame* f = nullptr;
    for (const ProfilerData::Frame& x : data.frames)
        if (m_selected != 0 ? x.cpu.number == m_selected : (!gpu || x.gpu)) f = &x;
    if (!f || (gpu && !f->gpu)) {
        note(f ? "The GPU's times for this frame weren't recorded." : "Nothing recorded yet.");
        return;
    }
    constexpr float kPercent = 34.0f;
    double all = gpu ? 0.0 : f->cpu.ms; // what 100% is: passes can overlap on the GPU, so there it's their sum
    if (gpu)
        for (const rhi::GpuPassTime& t : f->gpu->passes) all += t.ms;
    const auto add = [&](const std::string& name, double ms, float indent) {
        row(name, indent, std::format("{:.2f}", ms), all > 0.0 ? std::format("{:.0f}", ms / all * 100.0) : "", kPercent, false);
    };
    row(std::format("FRAME {} · {}", f->cpu.number, gpu ? "GPU PASSES" : "MAIN THREAD"), 0.0f, "MS", "%", kPercent, true);
    const float indent = 14.0f;
    if (!gpu) {
        add("Frame", f->cpu.ms, 0.0f);
        for (const ProfileEntry& e : f->cpu.entries)
            add(e.calls > 1 ? std::format("{} ×{}", e.name, e.calls) : e.name, e.ms, indent * static_cast<float>(e.depth + 1));
        return;
    }
    row("Start to end", 0.0f, std::format("{:.2f}", f->gpu->totalMs), " ", kPercent, false);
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
    for (const Pass& x : passes) add(x.count > 1 ? std::format("{} ×{}", x.name, x.count) : x.name, x.ms, indent);
    if (all > f->gpu->totalMs * 1.01) {
        ImGui::Dummy({0.0f, 4.0f});
        note("Passes overlap on this GPU, so they add up to more.");
    }
}

void ProfilerPanel::drawMemory(const ProfilerData& data) {
    constexpr float kSize = 84.0f;
    const rhi::GpuMemory& g = data.gpuMemory;
    const auto add = [&](const char* name, float indent, const std::string& count, u64 bytes) {
        row(name, indent, count.empty() ? " " : count, megabytes(bytes), kSize, false);
    };
    row("MEMORY", 0.0f, "COUNT", "SIZE", kSize, true);
    add("GPU memory", 0.0f, "", g.heapBytes);
    add("Textures", 14.0f, std::to_string(g.textures), g.textureBytes);
    add("Buffers", 14.0f, std::to_string(g.buffers), g.bufferBytes);
    const u64 known = g.textureBytes + g.bufferBytes;
    add("Window, pools and the rest", 14.0f, "", g.heapBytes > known ? g.heapBytes - known : 0);
    if (g.budgetBytes != 0) add("GPU budget from the system", 0.0f, "", g.budgetBytes);
    add("Main memory (the whole editor)", 0.0f, "", data.processMemory);
}

void ProfilerPanel::draw(EditorContext& ctx) {
    ProfilerData& data = *ctx.profiler;
    data.visible = true;
    drawToolbar(data);
    ImGui::Dummy({0.0f, 2.0f});
    if (view == kMemory) {
        ImGui::BeginChild("##memory");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
        drawMemory(data);
        ImGui::PopStyleVar();
        ImGui::EndChild();
        return;
    }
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
