#pragma once

#include "Panel.h"

#include <functional>
#include <string>
#include <unordered_set>

namespace ayana::editor {

// Browser for the project's Assets folder (AssetDatabase): folder tree on the
// left, the current folder's contents as tiles or a list on the right, with
// search across all assets. Built-in engine assets live in an "Engine" folder.
class AssetsPanel final : public Panel {
public:
    AssetsPanel();
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;
    SizeLimits sizeLimits() const override { return {{340.0f, 150.0f}, {FLT_MAX, 640.0f}}; }

    static constexpr const char* kEngineFolder = "#engine"; // virtual folder for built-in assets

private:
    audio::Voice m_preview;   // audio asset previewed by double-click
    std::string m_previewPath;
    void drawFolderTree(EditorContext& ctx);
    void drawFolderRow(EditorContext& ctx, const std::string& path, const std::string& label, int depth,
                       bool hasChildren, const char* icon, ImU32 iconColor);
    void drawBreadcrumb(EditorContext& ctx);
    void drawContents(EditorContext& ctx);
    void itemContextMenu(EditorContext& ctx, const assets::AssetInfo& asset);
    void drawDialogs(EditorContext& ctx);
    // The UI workspace's view (polish 3.18, mockup 09): UI documents, fonts and images in one grid, with
    // + UI Document and Add Font...; "All files" goes back to the folders.
    void drawUiAssets(EditorContext& ctx);
    bool m_allFiles = false;
    std::function<void()> m_later; // what a menu asked for, once the list is drawn
    void createItems(EditorContext& ctx);
    void folderMenu(EditorContext& ctx);
    void projectItems(EditorContext& ctx, const assets::AssetInfo* a);
    static void report(const std::string& error);
    std::string m_renameTarget, m_deleteTarget;
    std::string m_makePrefabOf; // a model, asked for from its menu
    char m_nameBuf[128] = {};
    bool m_openRename = false, m_openDelete = false;

    std::string m_folder;         // current folder ("" = Assets root)
    void openAsset(EditorContext& ctx, const assets::AssetInfo& a);
    std::string m_selected;       // selected asset path
    std::string m_published;      // what it last put in EditorContext::selectedAsset
    void publishSelection(EditorContext& ctx);
    std::unordered_set<std::string> m_collapsed;
    bool m_listView = false;
    char m_search[128] = {};
};

// Icon and color for an asset type (shared with the command palette).
const char* assetTypeIcon(assets::AssetType type);
ImU32 assetTypeColor(assets::AssetType type);

} // namespace ayana::editor
