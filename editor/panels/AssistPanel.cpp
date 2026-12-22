#include "AssistPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"
#include "assist/AssistSession.h"
#include "assist/MockProvider.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <utility>

namespace ayana::editor {

namespace {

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
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, metrics().radiusCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    const bool visible = ImGui::BeginChild(id, {width, 0.0f},
                                           ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders |
                                               ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    return visible;
}

// An icon at the start of a line, with the line's text indented after it.
void iconLine(const char* icon, ImU32 iconColor, std::string_view text, ImFont* font, float size, ImU32 color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ui::drawIcon(ImGui::GetWindowDrawList(), icon, {p.x + 7.0f, p.y + size * 0.5f + 1.0f}, metrics().iconSize,
                 iconColor);
    ImGui::Indent(20.0f);
    wrapped(text, font, size, color);
    ImGui::Unindent(20.0f);
}

} // namespace

AssistPanel::AssistPanel() : Panel("Assist", "Assist", icons::kSparkles) {}

std::vector<HeaderAction> AssistPanel::headerActions() const {
    const bool empty = (!m_session || m_session->entries().empty()) && m_agentDecided.empty();
    return {{icons::kTrash, "Clear the conversation", false, empty}};
}

void AssistPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) clear();
}

bool AssistPanel::submit(std::string_view prompt) {
    if (!m_session) return false;
    const auto first = prompt.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return false;
    prompt = prompt.substr(first, prompt.find_last_not_of(" \t\r\n") - first + 1);
    if (!m_session->submit(std::string(prompt))) return false;
    m_scrollToEnd = true;
    return true;
}

void AssistPanel::clear() {
    m_agentDecided.clear();
    if (m_session) m_session->clear();
}

void AssistPanel::setAgentCards(std::vector<AgentCard> waiting) {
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

void AssistPanel::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    m_reduceMotion = ctx.reduceMotion;
    if (m_session) { // follow the conversation as it grows
        const auto& entries = m_session->entries();
        const usize text = entries.empty() ? 0 : entries.back().text.size();
        if (entries.size() != m_seenEntries || text != m_seenText) m_scrollToEnd = true;
        m_seenEntries = entries.size();
        m_seenText = text;
    }

    drawFirstLine(ctx);
    const float composer = m.inputHeight + 30.0f;
    drawConversation(std::max(40.0f, ImGui::GetContentRegionAvail().y - composer));
    drawComposer();

    const Pressed pressed = std::exchange(m_pressed, Pressed::None);
    if (pressed == Pressed::Agent) decideAgent(m_pressedId, m_pressedAccept);
    if (pressed == Pressed::Assist && m_session) {
        if (m_pressedAccept) m_session->accept(m_pressedId);
        else m_session->reject(m_pressedId);
    }
}

// The first line: who Assist talks to, the agents connected (Ayana MCP), and Clear.
void AssistPanel::drawFirstLine(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    std::string line = "Assist";
    std::string tip = "No project is open.";
    if (m_session) {
        const assist::IAIProvider& p = m_session->provider();
        line = p.model().empty() ? p.name() + " provider" : p.model();
        tip = p.sendsProjectData()
                  ? std::format("Requests go to {}, with what Assist reads from this project.", p.name())
                  : "The mock provider answers a few example requests. It calls no AI service and sends nothing.";
    }
    if (!m_agentsLine.empty()) {
        line += " · " + m_agentsLine;
        tip += "\nAI agents connected through Ayana MCP (Project Settings > AI) send their changes as cards too.";
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float th = ui::textSize(fonts().semibold, m.fontUi, line).y, h = m.fieldHeight; // as the other panels' first lines
    ui::drawIcon(ImGui::GetWindowDrawList(), icons::kSparkles, {p.x + 7.0f, p.y + h * 0.5f}, m.iconSize,
                 c.brand.u32());
    ImGui::SetCursorScreenPos({p.x + 20.0f, IM_ROUND(p.y + (h - th) * 0.5f)});
    const float room = ImGui::GetWindowWidth() - actionsWidth() - ImGui::GetStyle().WindowPadding.x - 18.0f -
                       ImGui::GetCursorPosX();
    ImGui::PushClipRect(ImGui::GetCursorScreenPos(), {ImGui::GetCursorScreenPos().x + std::max(0.0f, room), p.y + h + 2.0f},
                        true);
    ui::text(line, fonts().semibold, m.fontUi, c.textSecondary.u32());
    ImGui::PopClipRect();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.c_str());
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                                  ImGui::GetWindowWidth() - actionsWidth() - ImGui::GetStyle().WindowPadding.x));
    ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, p.y});
    drawActions(ctx);
}

void AssistPanel::drawConversation(float height) {
    ImGui::BeginChild("##conversation", {0.0f, height});
    for (const AgentDecided& d : m_agentDecided) {
        bool accept = false;
        drawCard(std::format("agent{}", d.card.id).c_str(),
                 {"PROPOSAL · " + d.card.agent, d.card.title, &d.card.lines, false, d.outcome, d.ok}, accept);
    }
    for (const AgentCard& card : m_agentWaiting) {
        bool accept = false;
        if (drawCard(std::format("agent{}", card.id).c_str(),
                     {"PROPOSAL · " + card.agent, card.title, &card.lines, true, {}, false}, accept)) {
            m_pressed = Pressed::Agent;
            m_pressedId = card.id;
            m_pressedAccept = accept;
        }
    }
    if ((!m_session || m_session->entries().empty()) && m_agentDecided.empty() && m_agentWaiting.empty()) drawEmpty();
    else drawEntries();
    if (m_scrollToEnd) {
        ImGui::SetScrollHereY(1.0f);
        // Blocks size themselves over two frames: keep following until the height settles.
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) m_scrollToEnd = false;
    }
    ImGui::EndChild();
}

void AssistPanel::drawEmpty() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::Dummy({0.0f, 6.0f});
    wrapped("Ask for help building your game.", fonts().semibold, m.fontUi, c.textPrimary.u32());
    if (!m_session) {
        if (m_blocked.empty()) {
            wrapped("Open a project to use Assist.", fonts().regular, m.fontUi, c.textMuted.u32());
            return;
        }
        wrapped(m_blocked, fonts().regular, m.fontUi, c.textSecondary.u32());
        ImGui::Dummy({0.0f, 4.0f});
        const float w = ui::textSize(fonts().semibold, m.fontUi, m_blockedButton).x + 32.0f;
        if (m_blockedFix && ui::secondaryButton("##fix", nullptr, m_blockedButton, {w, m.inputHeight + 2.0f}))
            m_blockedFix();
        return;
    }
    wrapped("Assist reads your scene and proposes changes as cards you accept or reject. Each accepted change is one "
            "undo step.",
            fonts().regular, m.fontUi, c.textMuted.u32());
    if (!m_session->provider().sendsProjectData())
        wrapped("For now it runs a mock provider: it knows the requests below and calls no AI service.",
                fonts().regular, m.fontUi, c.textMuted.u32());
    ImGui::Dummy({0.0f, 4.0f});
    ui::text("Try", fonts().semibold, m.fontCaption, c.textFaint.u32());
    for (const char* example : assist::kMockExamplePrompts) {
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

void AssistPanel::drawEntries() {
    if (!m_session) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const auto& entries = m_session->entries();
    using K = assist::Entry::Kind;
    for (usize i = 0; i < entries.size(); ++i) {
        const assist::Entry& e = entries[i];
        ImGui::PushID(static_cast<int>(i));
        // Tool lines sit close under what came before; everything else gets a little room.
        ImGui::Dummy({0.0f, e.kind == K::ToolLine ? 0.0f : 4.0f});
        switch (e.kind) {
        case K::User: {
            const float avail = ImGui::GetContentRegionAvail().x;
            const float textW = ui::textSize(fonts().regular, m.fontUi, e.text).x + 20.0f;
            const float w = std::min(avail - 24.0f, std::max(60.0f, textW));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - w);
            if (beginBlock("##user", c.bgSelected.u32(), c.borderControl.u32(), {9.0f, 6.0f}, w))
                wrapped(e.text, fonts().regular, m.fontUi, c.textOnSelected.u32());
            ImGui::EndChild();
            break;
        }
        case K::Reply: iconLine(icons::kSparkles, c.brand.u32(), e.text, fonts().regular, m.fontUi, c.textPrimary.u32()); break;
        case K::ToolLine:
            ImGui::Indent(20.0f);
            iconLine(icons::kSearch, c.textFaint.u32(), e.text, fonts().regular, m.fontCaption, c.textMuted.u32());
            ImGui::Unindent(20.0f);
            break;
        case K::Card: {
            const bool waiting = std::ranges::any_of(m_session->cards(), [&](const assist::AssistCard& card) {
                return card.id == e.card;
            });
            std::string outcome;
            bool ok = false;
            if (e.outcome == "Accepted") {
                outcome = std::format("Accepted. Applied as one undo step, \"Assist: {}\".", e.text);
                ok = true;
            } else if (e.outcome == "Rejected") {
                outcome = "Rejected. Nothing changed.";
            } else if (!e.outcome.empty()) {
                outcome = "It couldn't be applied, so nothing changed. " + e.outcome;
            }
            ImGui::Indent(20.0f);
            bool accept = false;
            if (drawCard("##card", {"PROPOSAL · Assist", e.text, &e.lines, waiting, outcome, ok}, accept)) {
                m_pressed = Pressed::Assist;
                m_pressedId = e.card;
                m_pressedAccept = accept;
            }
            ImGui::Unindent(20.0f);
            break;
        }
        case K::Notice:
            ImGui::Indent(20.0f);
            wrapped(e.text, fonts().regular, m.fontCaption, c.textMuted.u32());
            ImGui::Unindent(20.0f);
            break;
        case K::Error:
            iconLine(icons::kCircleAlert, c.statusError.u32(), e.text, fonts().regular, m.fontUi, c.textSecondary.u32());
            break;
        }
        ImGui::PopID();
    }
    // Waiting for the provider (or a run tool): three dots that take turns (still, with "Reduce motion").
    const bool streaming = !entries.empty() && entries.back().kind == K::Reply;
    if (m_session->busy() && !m_session->waitingForCards() && !streaming) {
        ImGui::Dummy({0.0f, 4.0f});
        const int lit = m_reduceMotion ? -1 : static_cast<int>(ImGui::GetTime() * 4.0) % 3;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ui::drawIcon(dl, icons::kSparkles, {p.x + 7.0f, p.y + 7.0f}, m.iconSize, c.brand.u32());
        for (int d = 0; d < 3; ++d)
            dl->AddCircleFilled({p.x + 26.0f + 9.0f * static_cast<float>(d), p.y + 8.0f}, 2.5f,
                                (d == lit ? c.textPrimary : c.textFaint).u32());
        ImGui::Dummy({60.0f, 16.0f});
    }
}

// A Proposal (D-165): a caption, the title, one row per change (additions get a plus, removals a minus, everything
// else a change mark; STYLE.md, Assist), then Accept and Reject, or what happened.
bool AssistPanel::drawCard(const char* id, const CardView& card, bool& accept) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    bool pressed = false;
    ImGui::PushID(id);
    ImGui::Dummy({0.0f, 4.0f});
    if (beginBlock("##cardBlock", c.bgRaised.u32(), c.borderControl.u32(), {10.0f, 9.0f}, 0.0f)) {
        ui::drawIcon(ImGui::GetWindowDrawList(), icons::kSparkles,
                     {ImGui::GetCursorScreenPos().x + 6.0f, ImGui::GetCursorScreenPos().y + 6.0f}, m.iconSize - 2.0f,
                     c.brand.u32());
        ImGui::Indent(16.0f);
        ui::text(card.caption, fonts().semibold, m.fontCaption, c.textFaint.u32());
        ImGui::Unindent(16.0f);
        if (!card.title.empty()) wrapped(card.title, fonts().semibold, m.fontUi, c.textPrimary.u32());
        if (card.lines)
            for (const std::string& line : *card.lines) {
                const bool add = line.starts_with("Create") || line.starts_with("Instantiate");
                const bool remove = line.starts_with("Delete") || line.starts_with("Remove");
                const char* icon = add ? icons::kPlus : remove ? icons::kMinus : icons::kSettings;
                const Color& tint = add ? c.statusOk : remove ? c.statusError : c.statusInfo;
                iconLine(icon, tint.u32(), line, fonts().regular, m.fontUi, c.textSecondary.u32());
            }
        ImGui::Dummy({0.0f, 2.0f});
        if (card.waiting) {
            ImGui::BeginDisabled(!m_canApply);
            if (ui::primaryButton("##accept", icons::kCheck, "Accept", {92.0f, m.inputHeight + 4.0f})) {
                pressed = true;
                accept = true;
            }
            ImGui::EndDisabled();
            if (!m_canApply && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Changes wait until you Stop: the editor doesn't edit a running game.");
            ImGui::SameLine();
            if (ui::secondaryButton("##reject", icons::kX, "Reject", {88.0f, m.inputHeight + 4.0f})) {
                pressed = true;
                accept = false;
            }
        } else if (!card.outcome.empty()) {
            wrapped(card.outcome, fonts().regular, m.fontUi, (card.ok ? c.statusOk : c.textMuted).u32());
        }
    }
    ImGui::EndChild();
    ImGui::PopID();
    return pressed;
}

// The input, Send (Stop while a request runs), and what's in use.
void AssistPanel::drawComposer() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::Dummy({0.0f, 2.0f});
    const bool busy = m_session && m_session->busy();
    const float button = m.inputHeight + 2.0f;
    ImGui::BeginDisabled(!m_session);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - button - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputTextWithHint("##prompt", "Ask Assist...", m_input, sizeof(m_input),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (busy) {
        if (ui::iconButton("##stop", icons::kSquare, button, "Stop", false)) m_session->stop();
    } else if ((ui::iconButton("##send", icons::kArrowRight, button, "Send (Enter)", false) || enter) &&
               submit(m_input)) {
        m_input[0] = '\0';
    }
    ImGui::EndDisabled();
    std::string footer = m_blocked.empty() ? "Open a project to use Assist." : "Nothing is sent until Assist is set up.";
    if (m_session) {
        const assist::IAIProvider& p = m_session->provider();
        footer = p.sendsProjectData() ? std::format("Sends this project's data to {}.", p.name())
                                      : "Mock provider · nothing leaves this computer.";
    }
    ui::text(footer, fonts().regular, m.fontCaption, c.textFaint.u32());
}

} // namespace ayana::editor
