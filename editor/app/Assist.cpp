// Ayana Assist in the editor (M3-B1, D-195): one conversation per open project. The session runs B0's tools against
// the open scene and turns Proposals into cards; Accept applies one through EditorCommands as one undo step named
// "Assist: <title>".
//
// The provider comes from Preferences > AI: the mock (no network, nothing sent), or OpenAI or Anthropic with a key
// from the OS's store (or OPENAI_API_KEY / ANTHROPIC_API_KEY) and the project's consent (D-197, D-198). Without a key
// or consent, the panel says what's missing and where to fix it; nothing is sent.

#include "AssistApply.h"
#include "EditorApp.h"

#include "assist/GraphHelp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>

#include "../panels/AssistPanel.h"
#include "../panels/CodePanel.h"
#include "assist/Anthropic.h"
#include "assist/Keys.h"
#include "assist/MockProvider.h"
#include "assist/OpenAI.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <format>

namespace ayana::editor {

namespace {

// The cloud provider Preferences > AI names, with its key; null for the mock.
const assist::KeyProvider* cloudProvider(const std::string& provider) {
    if (provider == "openai") return &assist::kOpenAIKey;
    if (provider == "anthropic") return &assist::kAnthropicKey;
    return nullptr;
}

} // namespace

void EditorApp::startAssist() {
    m_assist.reset();
    m_assistDirty = true; // built on the next update, from the preferences and the project's consent
}

// A new session for the current provider. Changing the provider, model, key or consent starts a new conversation;
// unchecking consent ends a running one (D-198).
void EditorApp::rebuildAssist() {
    m_assistDirty = false;
    m_assist.reset();
    std::string blocked, button;
    std::function<void()> fix;
    std::unique_ptr<assist::IAIProvider> provider;
    if (const assist::KeyProvider* cloud = cloudProvider(m_prefs.aiProvider)) {
        const std::string name(cloud->name);
        if (!m_agentSettings.assistMaySend(cloud->id)) {
            blocked = std::format("Assist is set to use {}. It needs your OK to send this project's data there.", name);
            button = "Open Project Settings";
            fix = [this] { openProjectSettings(ProjectPage::Ai); };
        } else if (assist::ApiKey key = assist::findApiKey(*cloud); key.value.empty()) {
            blocked = std::format("Assist is set to use {0}. Add your {0} API key in Preferences > AI.", name);
            button = "Open Preferences";
            fix = [this] { openPreferences(10); };
        } else {
            std::filesystem::path record;
            if (const char* dir = std::getenv("AYANA_ASSIST_RECORD"); dir && *dir) {
                record = dir;
                log::info("Assist: recording {} requests and streams in {}", name, dir);
            }
            const std::string from =
                key.source == assist::ApiKey::Source::Store ? assist::keystore::backend() : std::string(cloud->envVar);
            if (cloud == &assist::kOpenAIKey) {
                assist::OpenAIConfig config;
                config.apiKey = std::move(key.value);
                if (assist::findOpenAIModel(m_prefs.openaiModel)) config.model = m_prefs.openaiModel;
                config.effort = m_prefs.openaiEffort;
                config.record = record;
                log::info("Assist: OpenAI, {} ({} effort), key from {}", config.model, config.effort, from);
                provider = std::make_unique<assist::OpenAIProvider>(std::move(config));
            } else {
                assist::AnthropicConfig config;
                config.apiKey = std::move(key.value);
                if (assist::findAnthropicModel(m_prefs.anthropicModel)) config.model = m_prefs.anthropicModel;
                config.effort = m_prefs.anthropicEffort;
                config.record = record;
                log::info("Assist: Anthropic, {} ({} effort), key from {}", config.model, config.effort, from);
                provider = std::make_unique<assist::AnthropicProvider>(std::move(config));
            }
        }
    } else {
        provider = std::make_unique<assist::MockProvider>(3); // a few words a frame, so replies stream in
    }
    if (m_assistPanel) m_assistPanel->setBlocked(blocked, button, fix);
    if (!provider || !m_project) return;
    m_assist = std::make_unique<assist::AssistSession>(
        assist::AssistSession::Env{
            [this] { return toolContext(); },
            [this](const assist::Proposal& p) { return assist::check(p, m_scene, &m_prefabs, m_ctx.scriptTexts.read, [this](const std::string& f, const std::string& t) { return lookAtGraph(f, t); }); },
            [this](const assist::Proposal& p) { return assist::describe(p, m_scene, [this](const std::string& f, const std::string& t) { return lookAtGraph(f, t); }); },
            [this](const assist::Proposal& p) {
                if (m_ctx.playing) return assist::ApplyResult{"The game is running: changes wait until Stop.", {}};
                return applyProposal(m_ctx, m_commands, p, "Assist: " + (p.title.empty() ? std::string("Change") : p.title));
            },
            // Play, stop, playtest and screenshot act at once, as for agents (D-168, D-199).
            [this](const assist::Tool& tool, const assist::Json& args, std::function<void(assist::ToolResult)> reply) {
                runAgentTool(tool, args, std::move(reply));
            },
        },
        std::move(provider));
}

void EditorApp::updateAssist() {
    if (!m_project) {
        m_assist.reset();
    } else if (m_assistDirty) {
        rebuildAssist();
    }
    if (m_assist) m_assist->update();
    if (m_assistPanel) m_assistPanel->setSession(m_assist.get(), !m_ctx.playing);
    showSuggestion();
}

// --- The Code panel (TODO 8.4, D-424) ---

void EditorApp::installScriptHelp() {
    m_ctx.scriptTexts.read = [this](const std::string& file) -> std::optional<std::string> {
        if (!m_project) return std::nullopt;
        const std::filesystem::path path = (m_project->root / file).lexically_normal();
        if (std::optional<std::string> text = m_codePanel ? m_codePanel->unsavedText(path) : std::nullopt) return text;
        return readTextFile(path);
    };
    m_ctx.scriptTexts.write = [this](const std::string& file, const std::string& text) -> std::string {
        if (!m_project) return "no project";
        const std::filesystem::path path = (m_project->root / file).lexically_normal();
        std::string error = m_ctx.files.write(path, text, "Change " + path.filename().string());
        if (error.empty() && m_codePanel) m_codePanel->written(path, text);
        return error;
    };
    m_codePanel->askAssist = [this](const assist::ScriptQuestion& q) {
        showPanel("Assist"); // which says what's missing when it isn't set up
        if (!m_assist) return std::string();
        if (!m_assist->submit(assist::requestText(q), assist::attachedText(q))) return std::string("Assist is busy with another request");
        return std::string();
    };
    m_ctx.flow.ask = [this](const std::string& path, const std::string& text, const std::string& wanted) {
        showPanel("Assist");
        const assist::GraphQuestion q{"Assets/" + path, wanted, text};
        if (!m_assist) return std::string(); // the panel says what's missing
        return m_assist->submit(assist::requestText(q), assist::attachedText(q)) ? std::string() : std::string("Assist is busy with another request");
    };
    m_codePanel->onSuggestion = [this](u64 card, bool accept) {
        if (!m_assist) return;
        if (accept) m_assist->accept(card);
        else m_assist->reject(card);
    };
}

// The first waiting card that changes a script is shown in the Code panel too, where it would be.
void EditorApp::showSuggestion() {
    if (!m_codePanel) return;
    if (m_assist)
        for (const assist::AssistCard& card : m_assist->cards()) {
            if (std::ranges::none_of(card.proposal.operations, [](const assist::Operation& o) { return o.kind == assist::Operation::Kind::EditScript; })) continue;
            if (const double now = ImGui::GetTime(); m_codePanel->suggestion().id != card.id || now - m_suggestionAt > 0.5) { // the script may be written in meanwhile
                m_suggestionAt = now;
                m_codePanel->suggest({card.id, card.proposal.title, assist::scriptChanges(card.proposal, m_ctx.scriptTexts.read), card.proposal.operations.size()}, m_project->root);
            }
            m_codePanel->canAccept(!m_ctx.playing);
            return;
        }
    m_codePanel->suggest({}, {});
}

// --- Preferences > AI: the key ---------------------------------------------------------------------------------------

std::string EditorApp::assistKeyStatus() {
    const assist::KeyProvider* cloud = cloudProvider(m_prefs.aiProvider);
    if (!cloud) return {};
    if (m_assistKeyFor != cloud->id) { // the provider changed: its own key
        m_assistKeyFor = cloud->id;
        m_assistKeyKnown = false;
        m_assistKeyMessage.clear();
    }
    if (!m_assistKeyMessage.empty()) return m_assistKeyMessage;
    if (!m_assistKeyKnown) { // read once, then after Save or Remove (a store read may ask the OS for permission)
        m_assistKeySource = assist::findApiKey(*cloud).source;
        m_assistKeyKnown = true;
    }
    switch (m_assistKeySource) {
    case assist::ApiKey::Source::Store: return std::format("A key is saved in the {}", assist::keystore::backend());
    case assist::ApiKey::Source::Environment: return std::format("Using {} from the environment (not stored)", cloud->envVar);
    case assist::ApiKey::Source::None: break;
    }
    if (!assist::keystore::available()) return std::format("No keyring here: set {} in the editor's environment", cloud->envVar);
    return std::format("No key yet: paste one from {}",
                       cloud == &assist::kOpenAIKey ? "platform.openai.com" : "platform.claude.com");
}

// The key field: what's typed is never shown, and a saved key is never shown back (only that one is saved).
void EditorApp::drawAssistKeyField(ImVec2 at) {
    const assist::KeyProvider* cloud = cloudProvider(m_prefs.aiProvider);
    if (!cloud) return;
    const ThemeMetrics& m = metrics();
    const bool canStore = assist::keystore::available();
    ImGui::SetCursorScreenPos(at);
    ImGui::BeginDisabled(!canStore);
    ImGui::SetNextItemWidth(250.0f);
    const bool enter = ImGui::InputTextWithHint("##apiKey", cloud == &assist::kOpenAIKey ? "Paste a key (sk-...)" : "Paste a key (sk-ant-...)",
                                                m_assistKeyInput,
                                                sizeof(m_assistKeyInput),
                                                ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine(0.0f, 8.0f);
    const bool save = ui::secondaryButton("##saveKey", nullptr, "Save", {64.0f, m.inputHeight});
    ImGui::EndDisabled();
    if ((enter || save) && m_assistKeyInput[0] != '\0') {
        std::string error;
        const std::string key = assist::cleanKey(m_assistKeyInput, error);
        if (key.empty()) {
            m_assistKeyMessage = error;
        } else if (std::string failed = assist::keystore::save(cloud->id, key); !failed.empty()) {
            m_assistKeyMessage = failed;
        } else {
            m_assistKeyMessage.clear();
            m_assistKeyKnown = false;
            m_assistDirty = true;
            log::info("Assist: the {} key was saved in the {}", cloud->name, assist::keystore::backend());
        }
        std::memset(m_assistKeyInput, 0, sizeof(m_assistKeyInput)); // don't keep the key around in memory
    }
    if (m_assistKeySource == assist::ApiKey::Source::Store && m_assistKeyKnown) {
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f);
        if (ui::linkButton("##removeKey", "Remove")) {
            m_assistKeyMessage = assist::keystore::remove(cloud->id);
            m_assistKeyKnown = false;
            m_assistDirty = true;
            if (m_assistKeyMessage.empty()) log::info("Assist: the {} key was removed", cloud->name);
        }
    }
}

// --- Project Settings > AI: consent (D-198) ------------------------------------------------------------------------

void EditorApp::drawAssistConsent() {
    const assist::KeyProvider* cloud = cloudProvider(m_prefs.aiProvider);
    if (!cloud) return; // the mock sends nothing: no consent to give
    const ThemeColors& c = colors();
    ImGui::Dummy({0.0f, 6.0f});
    bool on = m_agentSettings.assistMaySend(cloud->id);
    if (ui::checkbox("##assistConsent", on)) {
        m_agentSettings.assistConsent = on ? std::string(cloud->id) : std::string();
        if (!assist::saveAgentSettings(agentSettingsFile(), m_agentSettings))
            log::error("Couldn't write {}", agentSettingsFile().string());
        m_assistDirty = true; // unchecking ends a running conversation
        log::info("Assist: {} send this project's data to {}", on ? "may" : "may no longer", cloud->name);
    }
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(c.textPrimary.vec4(), "Let Assist send this project's data to %.*s", static_cast<int>(cloud->name.size()),
                       cloud->name.data());
    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.u32());
    const std::string said = std::format(
        "Assist sends your requests and what it reads (the scene, objects, assets' names, the script API, the Console, and "
        "a script when you ask about it in the Code panel) "
        "to {}, using your key. Its changes are still cards you accept. This setting is kept on this computer only.",
        cloud->name);
    ImGui::TextWrapped("%s", said.c_str());
    ImGui::PopStyleColor();
}

} // namespace ayana::editor
