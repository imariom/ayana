#pragma once

// Applying an accepted Proposal (D-165) through the editor's own commands, as ONE named undo step.

#include "EditorCommands.h"
#include "EditorContext.h"

#include "assist/Proposal.h"

#include <string>

namespace ayana::editor {

// Routes a Proposal's creations, deletions, renames, moves and prefab instances to EditorCommands, so they behave
// exactly like the same actions in the UI (names, spawn point, selection, prefab links).
class CommandsExecutor final : public assist::Executor {
public:
    CommandsExecutor(EditorContext& ctx, EditorCommands& commands) : m_ctx(ctx), m_commands(commands) {}
    scene::EntityId create(const std::string& kind, scene::EntityId parent, std::optional<math::vec3> position,
                           std::string& error) override;
    scene::EntityId instantiate(const std::string& prefab, scene::EntityId parent, std::optional<math::vec3> position,
                                std::string& error) override;
    void destroy(scene::EntityId id) override;
    void rename(scene::EntityId id, const std::string& name) override { m_commands.rename(id, name); }
    bool reparent(scene::EntityId id, scene::EntityId parent) override {
        return m_commands.reparent(id, parent, scene::kNoEntity);
    }
    std::string editScript(const assist::Operation& op) override;
    std::string makeGraph(const assist::Operation& op) override;
    std::string addScript(scene::EntityId id, const std::string& file) override;

private:
    EditorContext& m_ctx;
    EditorCommands& m_commands;
};

// Applies `proposal` between beginStep / endStep, named `stepName` ("Claude Code: Create Crate"). If an operation
// fails (check() should have caught it), what was applied is undone and the error returned.
assist::ApplyResult applyProposal(EditorContext& ctx, EditorCommands& commands, const assist::Proposal& proposal,
                                  const std::string& stepName);

} // namespace ayana::editor
