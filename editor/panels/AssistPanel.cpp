#include "AssistPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <format>
#include <utility>

namespace ayana::editor {

namespace {

constexpr float kThinkingSeconds = 0.9f;

// Text that wraps at the panel's (or card's) right edge.
void wrapped(std::string_view text, ImFont* font, float size, ImU32 color) {
    ImGui::PushFont(font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// A rounded block with padding that grows to fit what's drawn in it.
bool beginBlock(const char* id, ImU32 background, ImU32 border, ImVec2 padding, float width) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, metrics().radiusPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    const bool visible = ImGui::BeginChild(id, {width, 0.0f},
                                           ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders |
                                               ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    return visible;
}

} // namespace

AssistPanel::AssistPanel() : Panel("Assist", "Assist", icons::kSparkles) {}

std::vector<HeaderAction> AssistPanel::headerActions() const {
    return {{icons::kTrash, "Clear the conversation", false, m_messages.empty() && m_agentDecided.empty()}};
}

void AssistPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) clear();
}

void AssistPanel::submit(std::string_view prompt) {
    const auto first = prompt.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos || thinking()) return;
    prompt = prompt.substr(first, prompt.find_last_not_of(" \t\r\n") - first + 1);
    m_messages.push_back({true, std::string(prompt), {}, Decision::Pending});
    m_pending = prompt;
    m_thinking = kThinkingSeconds;
    m_scrollToEnd = true;
}

void AssistPanel::decide(usize message, bool accept) {
    if (!hasProposal(message) || m_messages[message].decision != Decision::Pending) return;
    m_messages[message].decision = accept ? Decision::Accepted : Decision::Rejected;
}

void AssistPanel::setAgentCards(std::vector<AgentCard> waiting, bool canApply) {
    m_agentCanApply = canApply;
    for (const AgentCard& c : waiting)
        if (std::ranges::none_of(m_agentWaiting, [&](const AgentCard& w) { return w.id == c.id; })) m_scrollToEnd = true;
    m_agentWaiting = std::move(waiting);
}

void AssistPanel::agentDecided(u64 id, std::string outcome, bool ok) {
    const auto it = std::ranges::find(m_agentWaiting, id, &AgentCard::id);
    if (it == m_agentWaiting.end()) return;
    m_agentDecided.push_back({std::move(*it), std::move(outcome), ok});
    m_agentWaiting.erase(it);
}

void AssistPanel::clear() {
    m_agentDecided.clear();
    m_messages.clear();
    m_pending.clear();
    m_thinking = 0.0f;
}

void AssistPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    m_reduceMotion = ctx.reduceMotion;
    if (thinking()) {
        m_thinking -= ImGui::GetIO().DeltaTime;
        if (m_thinking <= 0.0f) {
            m_thinking = 0.0f;
            m_messages.push_back({false, {}, assist::mock::replyTo(m_pending), Decision::Pending});
            m_pending.clear();
            m_scrollToEnd = true;
        }
    }

    // The first line: the agents connected (Ayana MCP), or that this is a preview; and the panel's action.
    if (!m_agentsLine.empty()) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = ui::textSize(fonts().semibold, m.fontUi, m_agentsLine).y;
        ui::drawIcon(ImGui::GetWindowDrawList(), icons::kSparkles, {p.x + 7.0f, p.y + h * 0.5f + 1.0f}, m.iconSize - 1.0f,
                     c.brand.u32());
        ImGui::SetCursorScreenPos({p.x + 18.0f, p.y});
        ui::text(m_agentsLine, fonts().semibold, m.fontUi, c.textSecondary.u32());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("AI agents connected through Ayana MCP (Project Settings > AI).\nTheir changes are cards "
                              "you Accept or Reject. The scripted examples are still a preview.");
    } else {
        ui::badge("PREVIEW", c.bgBadge.u32(), c.textPrimary.u32(), fonts().semibold);
        const float badgeMiddle = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        ImGui::SameLine();
        const float textHeight = ui::textSize(fonts().regular, m.fontCaption, "Scripted replies").y;
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, IM_ROUND(badgeMiddle - textHeight * 0.5f)});
        ui::text("Scripted replies", fonts().regular, m.fontCaption, c.textMuted.u32());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("No AI service is connected. Nothing is sent anywhere,\nand your project is never changed.");
    }
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                                  ImGui::GetWindowWidth() - actionsWidth() - ImGui::GetStyle().WindowPadding.x));
    drawActions(ctx);

    const float composer = m.inputHeight + 30.0f;
    drawConversation(std::max(40.0f, ImGui::GetContentRegionAvail().y - composer));
    drawComposer();
    if (m_agentPressed != 0) { // after drawing: the decision changes the lists drawn above
        const u64 id = std::exchange(m_agentPressed, 0);
        decideAgent(id, m_agentPressedAccept);
    }
}

void AssistPanel::drawConversation(float height) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::BeginChild("##conversation", {0.0f, height});
    for (const AgentDecided& d : m_agentDecided) drawAgentCard(d.card, &d);
    for (const AgentCard& card : m_agentWaiting) drawAgentCard(card, nullptr);
    if (m_messages.empty() && m_agentDecided.empty() && m_agentWaiting.empty()) {
        ImGui::Dummy({0.0f, 6.0f});
        wrapped("Ask for help building your game.", fonts().semibold, m.fontUi + 0.5f, c.textPrimary.u32());
        wrapped("Assist will propose changes for you to preview, then accept or reject. In this preview the answers "
                "are written in advance, and accepting changes nothing.",
                fonts().regular, m.fontUi, c.textMuted.u32());
        ImGui::Dummy({0.0f, 4.0f});
        ui::text("TRY", fonts().semibold, m.fontCaption, c.textFaint.u32());
        for (const char* example : assist::mock::kExamplePrompts) {
            ImGui::PushID(example);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const float h = m.rowHeight + 6.0f;
            if (ImGui::InvisibleButton("##example", {w, h})) submit(example);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, {p.x + w, p.y + h}, ImGui::IsItemHovered() ? c.bgHover.u32() : c.bgRaised.u32(),
                              m.radiusButton);
            dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), m.radiusButton);
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, example);
            dl->PushClipRect(p, {p.x + w - 8.0f, p.y + h}, true);
            ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 10.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                         c.textSecondary.u32(), example);
            dl->PopClipRect();
            ImGui::PopID();
        }
    }
    for (usize i = 0; i < m_messages.size(); ++i) {
        const Message& msg = m_messages[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Dummy({0.0f, 4.0f});
        if (msg.fromUser) {
            const float avail = ImGui::GetContentRegionAvail().x;
            const float textW = ui::textSize(fonts().regular, m.fontUi, msg.prompt).x + 20.0f;
            const float w = std::min(avail - 24.0f, std::max(60.0f, textW));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - w);
            if (beginBlock("##user", c.bgSelected.u32(), c.borderControl.u32(), {9.0f, 6.0f}, w))
                wrapped(msg.prompt, fonts().regular, m.fontUi, c.textOnSelected.u32());
            ImGui::EndChild();
        } else {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ui::drawIcon(ImGui::GetWindowDrawList(), icons::kSparkles, {p.x + 7.0f, p.y + 7.0f}, m.iconSize,
                         c.brand.u32());
            ImGui::Indent(20.0f);
            wrapped(msg.reply.text, fonts().regular, m.fontUi, c.textPrimary.u32());
            if (msg.reply.proposal) drawProposal(i);
            if (msg.reply.scripted)
                ui::text("Preview · scripted example", fonts().regular, m.fontCaption, c.textFaint.u32());
            ImGui::Unindent(20.0f);
        }
        ImGui::PopID();
    }
    if (thinking()) {
        ImGui::Dummy({0.0f, 4.0f});
        // Three dots that take turns (still, with "Reduce motion").
        const int lit = m_reduceMotion ? -1 : static_cast<int>(ImGui::GetTime() * 4.0) % 3;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ui::drawIcon(dl, icons::kSparkles, {p.x + 7.0f, p.y + 7.0f}, m.iconSize, c.brand.u32());
        for (int d = 0; d < 3; ++d)
            dl->AddCircleFilled({p.x + 26.0f + 9.0f * static_cast<float>(d), p.y + 8.0f}, 2.5f,
                                (d == lit ? c.textPrimary : c.textFaint).u32());
        ImGui::Dummy({60.0f, 16.0f});
    }
    if (m_scrollToEnd) {
        ImGui::SetScrollHereY(1.0f);
        // Blocks size themselves over two frames: keep following until the height settles.
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f && !thinking()) m_scrollToEnd = false;
    }
    ImGui::EndChild();
}

void AssistPanel::drawProposal(usize index) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const assist::mock::Proposal& proposal = *m_messages[index].reply.proposal;
    const Decision decision = m_messages[index].decision;
    if (beginBlock("##proposal", c.bgRaised.u32(), c.borderControl.u32(), {10.0f, 9.0f}, 0.0f)) {
        ui::text("PROPOSAL", fonts().semibold, m.fontCaption, c.textFaint.u32());
        wrapped(proposal.title, fonts().semibold, m.fontUi + 0.5f, c.textPrimary.u32());
        for (const assist::mock::Change& change : proposal.changes) {
            const bool modify = change.kind == assist::mock::Change::Kind::Modify;
            const char* icon = change.kind == assist::mock::Change::Kind::NewFile ? icons::kFileCode
                               : modify                                    ? icons::kSettings
                                                                           : icons::kPlus;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ui::drawIcon(ImGui::GetWindowDrawList(), icon, {p.x + 7.0f, p.y + 7.0f}, m.iconSize - 1.0f,
                         (modify ? c.statusInfo : c.statusOk).u32());
            ImGui::Indent(20.0f);
            wrapped(change.text, fonts().regular, m.fontUi, c.textSecondary.u32());
            ImGui::Unindent(20.0f);
        }
        if (!proposal.codeFile.empty()) {
            ImGui::Dummy({0.0f, 2.0f});
            ui::text(proposal.codeFile, fonts().mono, m.fontMono, c.textMuted.u32());
            ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.u32());
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 6.0f});
            const float lines =
                static_cast<float>(std::count(proposal.code.begin(), proposal.code.end(), '\n') + 1);
            const float codeH = std::min(lines * (m.fontMono + 4.0f) + 12.0f, 160.0f);
            if (ImGui::BeginChild("##code", {0.0f, codeH}, ImGuiChildFlags_AlwaysUseWindowPadding,
                                  ImGuiWindowFlags_HorizontalScrollbar)) {
                ImGui::PushFont(fonts().mono, m.fontMono);
                ImGui::PushStyleColor(ImGuiCol_Text, c.textSecondary.u32());
                ImGui::TextUnformatted(proposal.code.c_str());
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        ImGui::Dummy({0.0f, 2.0f});
        if (decision == Decision::Pending) {
            if (ui::primaryButton("##accept", icons::kCheck, "Accept", {92.0f, m.inputHeight + 4.0f}))
                decide(index, true);
            ImGui::SameLine();
            if (ui::secondaryButton("##reject", icons::kX, "Reject", {88.0f, m.inputHeight + 4.0f}))
                decide(index, false);
        } else if (decision == Decision::Accepted) {
            wrapped("Accepted. This is a preview, so nothing in your project changed.", fonts().regular, m.fontUi,
                    c.statusOk.u32());
        } else {
            wrapped("Rejected. Nothing changed.", fonts().regular, m.fontUi, c.textMuted.u32());
        }
    }
    ImGui::EndChild();
}

// A Proposal from an agent (D-165): the same card as the mock's, captioned with who sent it, one row per change.
void AssistPanel::drawAgentCard(const AgentCard& card, const AgentDecided* decided) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(std::format("agent{}", card.id).c_str());
    ImGui::Dummy({0.0f, 4.0f});
    if (beginBlock("##agentCard", c.bgRaised.u32(), c.borderControl.u32(), {10.0f, 9.0f}, 0.0f)) {
        ui::drawIcon(ImGui::GetWindowDrawList(), icons::kSparkles,
                     {ImGui::GetCursorScreenPos().x + 6.0f, ImGui::GetCursorScreenPos().y + 6.0f}, m.iconSize - 2.0f,
                     c.brand.u32());
        ImGui::Indent(16.0f);
        ui::text(std::format("PROPOSAL · {}", card.agent), fonts().semibold, m.fontCaption, c.textFaint.u32());
        ImGui::Unindent(16.0f);
        if (!card.title.empty()) wrapped(card.title, fonts().semibold, m.fontUi + 0.5f, c.textPrimary.u32());
        for (const std::string& line : card.lines) {
            // Additions get a plus, removals a minus, everything else a change mark (STYLE.md, Assist).
            const bool add = line.starts_with("Create") || line.starts_with("Instantiate");
            const bool remove = line.starts_with("Delete") || line.starts_with("Remove");
            const char* icon = add ? icons::kPlus : remove ? icons::kMinus : icons::kSettings;
            const Color& tint = add ? c.statusOk : remove ? c.statusError : c.statusInfo;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ui::drawIcon(ImGui::GetWindowDrawList(), icon, {p.x + 7.0f, p.y + 7.0f}, m.iconSize - 1.0f, tint.u32());
            ImGui::Indent(20.0f);
            wrapped(line, fonts().regular, m.fontUi, c.textSecondary.u32());
            ImGui::Unindent(20.0f);
        }
        ImGui::Dummy({0.0f, 2.0f});
        if (!decided) {
            ImGui::BeginDisabled(!m_agentCanApply);
            if (ui::primaryButton("##accept", icons::kCheck, "Accept", {92.0f, m.inputHeight + 4.0f})) {
                m_agentPressed = card.id;
                m_agentPressedAccept = true;
            }
            ImGui::EndDisabled();
            if (!m_agentCanApply && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Changes wait until you Stop: the editor doesn't edit a running game.");
            ImGui::SameLine();
            if (ui::secondaryButton("##reject", icons::kX, "Reject", {88.0f, m.inputHeight + 4.0f})) {
                m_agentPressed = card.id;
                m_agentPressedAccept = false;
            }
        } else {
            wrapped(decided->outcome, fonts().regular, m.fontUi, (decided->ok ? c.statusOk : c.textMuted).u32());
        }
    }
    ImGui::EndChild();
    ImGui::PopID();
}

void AssistPanel::drawComposer() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::Dummy({0.0f, 2.0f});
    const float button = m.inputHeight + 2.0f;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - button - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputTextWithHint("##prompt", "Ask Assist (preview)...", m_input, sizeof(m_input),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool send = ui::iconButton("##send", icons::kArrowRight, button, "Send (Enter)", false);
    if ((enter || send) && !thinking() && m_input[0] != '\0') {
        submit(m_input);
        m_input[0] = '\0';
    }
    ui::text("Nothing is sent. Your project isn't changed.", fonts().regular, m.fontCaption, c.textFaint.u32());
}

} // namespace ayana::editor
