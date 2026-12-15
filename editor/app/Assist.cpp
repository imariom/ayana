// Ayana Assist in the editor (M3-B1, D-195): one conversation per open project. The session runs B0's tools against
// the open scene and turns Proposals into cards; Accept applies one through EditorCommands as one undo step named
// "Assist: <title>".
//
// The provider comes from Preferences > AI: the mock (no network, nothing sent), or OpenAI with a key from the OS's
// store (or OPENAI_API_KEY) and the project's consent (D-197, D-198). Without a key or consent, the panel says what's
// missing and where to fix it; nothing is sent.

#include "AssistApply.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include "../panels/AssistPanel.h"
#include "assist/Keys.h"
#include "assist/MockProvider.h"
#include "assist/OpenAI.h"

#include <cstdlib>
#include <cstring>
#include <format>

namespace ayana::editor {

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
    if (m_prefs.aiProvider == "openai") {
        if (!m_agentSettings.assistMaySend("openai")) {
            blocked = "Assist is set to use OpenAI. It needs your OK to send this project's data there.";
            button = "Open Project Settings";
            fix = [this] { m_openProjectSettings = true; };
        } else if (assist::ApiKey key = assist::findApiKey(assist::kOpenAIKey); key.value.empty()) {
            blocked = "Assist is set to use OpenAI. Add your OpenAI API key in Preferences > AI.";
            button = "Open Preferences";
            fix = [this] { openPreferences(10); };
        } else {
            assist::OpenAIConfig config;
            config.apiKey = std::move(key.value);
            if (assist::findOpenAIModel(m_prefs.openaiModel)) config.model = m_prefs.openaiModel;
            config.effort = m_prefs.openaiEffort;
            if (const char* dir = std::getenv("AYANA_ASSIST_RECORD"); dir && *dir) {
                config.record = dir;
                log::info("Assist: recording OpenAI requests and streams in {}", dir);
            }
            log::info("Assist: OpenAI, {} ({} effort), key from {}", config.model, config.effort,
                      key.source == assist::ApiKey::Source::Store ? assist::keystore::backend() : "OPENAI_API_KEY");
            provider = std::make_unique<assist::OpenAIProvider>(std::move(config));
        }
    } else {
        provider = std::make_unique<assist::MockProvider>(3); // a few words a frame, so replies stream in
    }
    if (m_assistPanel) m_assistPanel->setBlocked(blocked, button, fix);
    if (!provider || !m_project) return;
    m_assist = std::make_unique<assist::AssistSession>(
        assist::AssistSession::Env{
            [this] { return toolContext(); },
            [this](const assist::Proposal& p) { return assist::check(p, m_scene, &m_prefabs); },
            [this](const assist::Proposal& p) { return assist::describe(p, m_scene); },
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
}

// --- Preferences > AI: the key ---------------------------------------------------------------------------------------

std::string EditorApp::assistKeyStatus() {
    if (!m_assistKeyMessage.empty()) return m_assistKeyMessage;
    if (!m_assistKeyKnown) { // read once, then after Save or Remove (a store read may ask the OS for permission)
        m_assistKeySource = assist::findApiKey(assist::kOpenAIKey).source;
        m_assistKeyKnown = true;
    }
    switch (m_assistKeySource) {
    case assist::ApiKey::Source::Store: return std::format("A key is saved in the {}", assist::keystore::backend());
    case assist::ApiKey::Source::Environment: return "Using OPENAI_API_KEY from the environment (not stored)";
    case assist::ApiKey::Source::None: break;
    }
    return assist::keystore::available()
               ? std::string("No key yet: paste one from platform.openai.com")
               : "No keyring here: set OPENAI_API_KEY in the editor's environment";
}

// The key field: what's typed is never shown, and a saved key is never shown back (only that one is saved).
void EditorApp::drawAssistKeyField(ImVec2 at) {
    const ThemeMetrics& m = metrics();
    const bool canStore = assist::keystore::available();
    ImGui::SetCursorScreenPos(at);
    ImGui::BeginDisabled(!canStore);
    ImGui::SetNextItemWidth(250.0f);
    const bool enter = ImGui::InputTextWithHint("##openaiKey", "Paste a key (sk-...)", m_assistKeyInput,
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
        } else if (std::string failed = assist::keystore::save(assist::kOpenAIKey.id, key); !failed.empty()) {
            m_assistKeyMessage = failed;
        } else {
            m_assistKeyMessage.clear();
            m_assistKeyKnown = false;
            m_assistDirty = true;
            log::info("Assist: the OpenAI key was saved in the {}", assist::keystore::backend());
        }
        std::memset(m_assistKeyInput, 0, sizeof(m_assistKeyInput)); // don't keep the key around in memory
    }
    if (m_assistKeySource == assist::ApiKey::Source::Store && m_assistKeyKnown) {
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f);
        if (ui::linkButton("##removeKey", "Remove")) {
            m_assistKeyMessage = assist::keystore::remove(assist::kOpenAIKey.id);
            m_assistKeyKnown = false;
            m_assistDirty = true;
            if (m_assistKeyMessage.empty()) log::info("Assist: the OpenAI key was removed");
        }
    }
}

// --- Project Settings > AI: consent (D-198) ------------------------------------------------------------------------

void EditorApp::drawAssistConsent() {
    if (m_prefs.aiProvider != "openai") return; // the mock sends nothing: no consent to give
    const ThemeColors& c = colors();
    ImGui::Dummy({0.0f, 6.0f});
    bool on = m_agentSettings.assistMaySend("openai");
    if (ui::checkbox("##assistConsent", on)) {
        m_agentSettings.assistConsent = on ? "openai" : "";
        if (!assist::saveAgentSettings(agentSettingsFile(), m_agentSettings))
            log::error("Couldn't write {}", agentSettingsFile().string());
        m_assistDirty = true; // unchecking ends a running conversation
        log::info("Assist: {} send this project's data to OpenAI", on ? "may" : "may no longer");
    }
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(c.textPrimary.vec4(), "Let Assist send this project's data to OpenAI");
    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.u32());
    ImGui::TextWrapped("Assist sends your requests and what it reads (the scene, objects, assets' names, the script API, the "
                       "Console) to OpenAI, using your key. Its changes are still cards you accept. This setting is kept "
                       "on this computer only.");
    ImGui::PopStyleColor();
}

} // namespace ayana::editor
