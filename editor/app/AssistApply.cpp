#include "AssistApply.h"

#include <ayana/core/Log.h>
#include <ayana/scene/ScriptList.h>

#include <array>
#include <filesystem>
#include <utility>

namespace ayana::editor {

namespace {

using C = EditorCommands::Create;

// assist::createKinds() names, in the Create menu's terms.
constexpr std::array<std::pair<const char*, C>, 25> kKinds = {{
    {"Empty", C::Empty},           {"Cube", C::Cube},
    {"Sphere", C::Sphere},         {"Sprite", C::Sprite},
    {"Tilemap", C::Tilemap},       {"DirectionalLight", C::DirectionalLight},
    {"Camera", C::Camera},         {"AudioSource", C::AudioSource},
    {"Light2D", C::Light2D},       {"ParticleEmitter", C::ParticleEmitter},
    {"UiCanvas", C::UiCanvas},     {"UiPanel", C::UiPanel},
    {"UiImage", C::UiImage},       {"UiText", C::UiText},
    {"UiRow", C::UiRow},           {"UiColumn", C::UiColumn},
    {"UiGrid", C::UiGrid},         {"UiButton", C::UiButton},
    {"UiToggle", C::UiToggle},     {"UiSlider", C::UiSlider},
    {"UiProgressBar", C::UiProgressBar}, {"UiScrollView", C::UiScrollView},
    {"UiTextInput", C::UiTextInput}, {"UiScrollbar", C::UiScrollbar},
    {"UiKeyboard", C::UiKeyboard},
}};

} // namespace

scene::EntityId CommandsExecutor::create(const std::string& kind, scene::EntityId parent,
                                         std::optional<math::vec3> position, std::string& error) {
    for (const auto& [name, what] : kKinds)
        if (kind == name) return m_commands.create(what, parent, position);
    error = "unknown kind '" + kind + "'";
    return scene::kNoEntity;
}

scene::EntityId CommandsExecutor::instantiate(const std::string& prefab, scene::EntityId parent,
                                              std::optional<math::vec3> position, std::string& error) {
    const scene::EntityId e = m_commands.instantiatePrefab(prefab, parent, position);
    if (e == scene::kNoEntity) error = "can't instantiate " + prefab;
    return e;
}

void CommandsExecutor::destroy(scene::EntityId id) {
    // Delete works on the selection, as in the UI.
    m_ctx.selected = id;
    m_ctx.selection = {id};
    m_commands.deleteSelected();
}

std::string CommandsExecutor::editScript(const assist::Operation& op) {
    std::optional<std::string> text = m_ctx.scriptTexts.read ? m_ctx.scriptTexts.read(op.file) : std::nullopt;
    if (!text || !m_ctx.scriptTexts.write) return "can't read it";
    if (std::string error = assist::editText(*text, op.from, op.to); !error.empty()) return error;
    return m_ctx.scriptTexts.write(op.file, *text);
}

std::string CommandsExecutor::makeGraph(const assist::Operation& op) { return m_ctx.flow.put ? m_ctx.flow.put(op.file, op.to) : assist::Executor::makeGraph(op); }

// As dragging it onto the object does.
std::string CommandsExecutor::addScript(scene::EntityId id, const std::string& file) {
    const std::string asset = file.starts_with("Assets/") ? file.substr(7) : file;
    if (file.ends_with(".flow")) {
        const auto script = m_ctx.flow.script ? m_ctx.flow.script(asset) : std::nullopt;
        if (!script) return "it hasn't written a script yet";
        scene::addScript(*m_ctx.scene, id, script->first, script->second);
    } else if (file.ends_with(".lua")) {
        scene::addScript(*m_ctx.scene, id, scene::ScriptLanguage::Lua, asset);
    } else { // the class has the file's name (D-057)
        scene::addScript(*m_ctx.scene, id, file.ends_with(".cs") ? scene::ScriptLanguage::CSharp : scene::ScriptLanguage::Cpp, std::filesystem::path(file).stem().string());
    }
    return {};
}

assist::ApplyResult applyProposal(EditorContext& ctx, EditorCommands& commands, const assist::Proposal& proposal,
                                  const std::string& stepName) {
    CommandsExecutor executor(ctx, commands);
    commands.beginStep(stepName);
    assist::ApplyResult result = assist::apply(proposal, *ctx.scene, executor);
    commands.markEdit(); // field and component edits write the scene directly, as the Inspector does
    commands.endStep();
    if (!result.error.empty()) {
        log::error("{}: {} (the step was undone)", stepName, result.error);
        if (commands.canUndo() && commands.undoName(commands.undoCount() - 1) == stepName) commands.undo();
    }
    return result;
}

} // namespace ayana::editor
