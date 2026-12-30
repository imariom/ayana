#include "NetworkPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/scripting/ScriptSystem.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace ayana::editor {

namespace {

constexpr float kLabel = 62.0f, kNumber = 54.0f, kColumn = 58.0f;

void note(const std::string& text) {
    const ThemeColors& c = colors();
    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

// A row's label; the field goes at what it returns.
float label(const char* text, const char* help) {
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(text, {kLabel, m.inputHeight});
    if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ui::helpTooltip(help);
    const float y = IM_ROUND(p.y + (m.inputHeight - ui::textSize(fonts().regular, m.fontUi, text).y) * 0.5f);
    ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {p.x, y}, colors().textSecondary.u32(), text);
    ImGui::SetCursorScreenPos({p.x + kLabel, p.y});
    return ImGui::GetContentRegionAvail().x;
}

bool slide(const char* text, const char* help, const char* id, float& v, float hi, float step, const std::string& shown) {
    const ThemeMetrics& m = metrics();
    const float w = std::clamp(label(text, help) - kNumber, 40.0f, 200.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool moved = ui::slider(id, v, 0.0f, hi, step, w);
    ui::debugRect(std::string("network.") + (id + 2));
    const float y = IM_ROUND(p.y + (m.inputHeight - ui::textSize(fonts().mono, m.fontMono, shown).y) * 0.5f);
    ui::drawText(ImGui::GetWindowDrawList(), fonts().mono, m.fontMono, {p.x + w + 8.0f, y}, colors().textPrimary.u32(), shown);
    return moved;
}

// A row of the players' table; `heading` is its first.
void row(const std::string& name, const std::string& ping, const std::string& lost, bool heading) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = heading ? 20.0f : m.rowHeight, w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::Dummy({w, h});
    ImFont* font = heading ? fonts().semibold : fonts().regular;
    ImFont* number = heading ? fonts().semibold : fonts().mono;
    const float size = heading ? m.fontCaption : m.fontUi, numberSize = heading ? m.fontCaption : m.fontMono;
    const ImU32 color = heading ? c.textSecondary.u32() : c.textPrimary.u32();
    const auto y = [&](ImFont* f, float s) { return IM_ROUND(p.y + (h - ui::textSize(f, s, "0").y) * 0.5f); };
    const auto right = [&](const std::string& t, float x) { ui::drawText(dl, number, numberSize, {IM_ROUND(x - ui::textSize(number, numberSize, t).x), y(number, numberSize)}, color, t); };
    ui::drawText(dl, font, size, {p.x, y(font, size)}, color, ui::shortened(font, size, name, w - 2.0f * kColumn - 6.0f));
    right(ping, p.x + w - kColumn);
    right(lost, p.x + w - 2.0f);
    dl->AddLine({p.x, p.y + h - 0.5f}, {p.x + w, p.y + h - 0.5f}, c.borderPanel.u32());
}

std::string rate(float bytes) { return bytes < 1000.0f ? std::format("{:.0f} B/s", bytes) : std::format("{:.1f} KB/s", bytes / 1000.0f); }

} // namespace

NetworkPanel::NetworkPanel() : Panel("Network", "Network", icons::kMonitorSmartphone) {}

void NetworkPanel::drawSettings(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    label("Players", "How many play when you press Play. You're the first, here in the Game view, and host the game. Each of the others gets a window.");
    static constexpr const char* kCounts[] = {"1", "2", "3", "4"};
    int chosen = ctx.playWith - 1;
    ImGui::BeginDisabled(ctx.playing);
    if (ui::segmented("##players", kCounts, chosen, m.inputHeight, 34.0f)) ctx.playWith = chosen + 1;
    ImGui::EndDisabled();
    ui::debugRect("network.players");
    slide("Lag", "How much longer a message takes there and back, to try the game as it is with someone far away. 50 to 150 ms are usual over the internet.",
          "##lag", ctx.playLag, 500.0f, 10.0f, std::format("{:.0f} ms", ctx.playLag));
    slide("Lost", "How many of the messages get lost, each way. Over a good connection it's hardly any; over a bad one 1 to 5%.", "##lost", ctx.playLost, 20.0f, 1.0f,
          std::format("{:.0f}%", ctx.playLost));
}

void NetworkPanel::drawGame(EditorContext& ctx) {
    const scripting::ScriptSystem::OnlineStatus s = ctx.playing && ctx.scripts ? ctx.scripts->onlineStatus() : scripting::ScriptSystem::OnlineStatus{};
    if (!s.online) {
        m_since = 0.0;
        if (s.joining) note("Joining a game...");
        else if (ctx.playing) note(s.problem.empty() ? "This game isn't a multiplayer one: no script has called net.host or net.join." : s.problem);
        else if (ctx.playWith == 1) note("Play starts the game for one player. With more, it's a multiplayer game from the start: a script hears \"net_ready\", and \"net_player_joined\" for each.");
        else note(std::format("Play opens {} here, whose {} your game. What they log is in the Console.", ctx.playWith == 2 ? "a window" : std::format("{} windows", ctx.playWith - 1),
                              ctx.playWith == 2 ? "player joins" : "players join"));
        return;
    }
    const double now = ImGui::GetTime();
    if (m_since == 0.0 || s.bytesOut < m_out || s.bytesIn < m_in) {
        m_since = now;
        m_in = s.bytesIn;
        m_out = s.bytesOut;
        m_inRate = m_outRate = 0.0f;
    } else if (now - m_since >= 1.0) {
        const auto each = static_cast<float>(1.0 / (now - m_since));
        m_inRate = static_cast<float>(s.bytesIn - m_in) * each;
        m_outRate = static_cast<float>(s.bytesOut - m_out) * each;
        m_since = now;
        m_in = s.bytesIn;
        m_out = s.bytesOut;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    row("Player", "Ping", "Lost", true);
    for (const auto& p : s.players) {
        const bool here = p.id == s.self;
        std::string name = std::format("{}  {}", p.id, p.name.empty() ? std::format("Player {}", p.id) : p.name);
        if (here) name += s.hosting ? "  (you, the host)" : "  (you)";
        else if (p.id == 1) name += "  (the host)";
        row(name, here || p.pingMs < 0 ? "–" : std::format("{} ms", p.pingMs), here ? "–" : std::format("{:.0f}%", p.lost * 100.0f), false);
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0.0f, 2.0f});
    note(std::format("{} shared object{}  ·  {} sent  ·  {} received", s.objects, s.objects == 1 ? "" : "s", rate(m_outRate), rate(m_inRate)));
}

void NetworkPanel::draw(EditorContext& ctx) {
    // The settings beside the players, or above them in a narrow panel.
    const bool beside = ImGui::GetContentRegionAvail().x >= 560.0f;
    ImGui::BeginChild("##settings", {beside ? 300.0f : 0.0f, beside ? 0.0f : 3.0f * (metrics().inputHeight + ImGui::GetStyle().ItemSpacing.y) + 4.0f});
    drawSettings(ctx);
    ImGui::EndChild();
    if (beside) ImGui::SameLine(0.0f, 24.0f);
    ImGui::BeginChild("##game");
    drawGame(ctx);
    ImGui::EndChild();
}

} // namespace ayana::editor
