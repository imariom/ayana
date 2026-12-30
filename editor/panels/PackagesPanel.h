#pragma once

#include "../app/Packages.h"
#include "Panel.h"

#include <optional>
#include <string>

namespace ayana::editor {

// The project's packages (TODO 7.2 c, D-406): what's there and where from, adding one from a folder, a .zip or a Git address
// after seeing what it holds, other versions, taking one out, and getting back the ones that are missing.
class PackagesPanel final : public Panel {
public:
    PackagesPanel();
    SizeLimits sizeLimits() const override { return {{280.0f, 200.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;

private:
    void drawToolbar(EditorContext& ctx);
    void drawMessages(EditorContext& ctx, const Packages::Info& info);
    void drawList(EditorContext& ctx, const Packages::Info& info);
    void drawDetails(EditorContext& ctx, const Packages::Item& item);
    void drawDialogs(EditorContext& ctx);

    std::string m_selected, m_error, m_remove;
    std::optional<Packages::Fetched> m_ask;
    char m_address[512] = {};
    bool m_askAddress = false, m_askRemove = false, m_removeLoses = false;
};

} // namespace ayana::editor
