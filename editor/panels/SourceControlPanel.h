#pragma once

#include "../app/SourceControl.h"
#include "Panel.h"

#include <set>
#include <string>

namespace ayana::editor {

// The project's Git repository (D-337): what changed since the last commit and what was changed in it, committing some or
// all of it, the branches, pulling and pushing, and the commits so far.
class SourceControlPanel final : public Panel {
public:
    SourceControlPanel();
    SizeLimits sizeLimits() const override { return {{280.0f, 200.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

private:
    void drawToolbar(EditorContext& ctx, const SourceControl::Info& info);
    void drawMessage(EditorContext& ctx, const SourceControl::Info& info);
    void drawFiles(EditorContext& ctx, const SourceControl::Info& info);
    void drawCommits(const SourceControl::Info& info);
    void drawDifference(EditorContext& ctx, const SourceControl::Info& info, bool instead);
    void drawDialogs(EditorContext& ctx);

    int m_view = 0;                    // changes, commits
    std::set<std::string> m_left;      // changed files that aren't committed
    std::string m_file, m_commit;      // the one whose changes show
    std::vector<SourceControl::File> m_discard;
    char m_message[2048] = {}, m_branch[128] = {};
    u64 m_done = 0;
    bool m_committing = false; // the message goes once it worked
    bool m_askDiscard = false, m_askBranch = false;
};

} // namespace ayana::editor
