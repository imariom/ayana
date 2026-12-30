// Packages in the editor (D-406): putting one in the project and taking it out, each as one undo step.
#include "EditorApp.h"

#include "../panels/ExtensionPanel.h"

#include <ayana/core/Files.h>

#include <format>
#include <fstream>

namespace ayana::editor {

namespace fs = std::filesystem;

void EditorApp::installPackageOps() {
    m_packages = std::make_unique<Packages>();
    m_ctx.packages = m_packages.get();
    EditorContext::PackageOps& ops = m_ctx.packageOps;

    ops.choose = [this](bool zip) {
        const auto chosen = [this](const std::vector<std::string>& paths) {
            if (!paths.empty()) m_packages->fetch(paths.front());
        };
        if (zip) m_platform->showOpenFileDialog(m_window.get(), {{"Packages", "zip"}}, {}, false, chosen);
        else m_platform->showOpenFolderDialog(m_window.get(), {}, chosen);
    };

    // The lock file as it will be, written and part of the step.
    const auto lock = [this](const std::function<void(packaging::PackageLock&)>& change) -> std::string {
        const fs::path root = m_project->root, file = root / "Packages" / packaging::kLockFile;
        std::string error;
        auto now = packaging::readPackageLock(root, error);
        if (!now) return error;
        const std::optional<std::string> before = readTextFile(file);
        change(*now);
        if (!packaging::writePackageLock(root, *now, error)) return error;
        m_commands.recordWrite(file, before, packaging::packageLockText(*now));
        return {};
    };
    const auto finish = [this](std::string error, bool changed) {
        m_commands.endStep();
        if (!error.empty() && changed) m_commands.undo(); // only what was done of this: with nothing done, the last step is the user's
        if (m_assets.isOpen()) applyAssetChanges(m_assets.refresh());
        m_packages->refresh();
        return error;
    };

    ops.place = [this, lock, finish](const packaging::FetchedPackage& f) -> std::string {
        if (!m_project || m_ctx.playing) return "Stop the game first.";
        const fs::path place = m_project->packagesDir() / f.package.id;
        std::error_code ec;
        const bool there = fs::exists(fs::symlink_status(place, ec));
        m_commands.beginStep(std::format("{} {} {}", there ? "Update" : "Install", f.package.name, f.package.version));
        if (there)
            if (const std::string error = m_commands.removeToStaging(place); !error.empty()) return finish(error, false);
        fs::create_directories(place.parent_path(), ec);
        fs::rename(f.files, place, ec);
        if (ec) return finish(std::format("Packages/{}: {}", f.package.id, ec.message()), there);
        m_commands.recordCreated(place);
        const std::string error = finish(lock([&](packaging::PackageLock& l) { l[f.package.id] = f.entry; }), true);
        if (error.empty()) log::info("{} {} is in Packages/{}", f.package.name, f.package.version, f.package.id);
        return error;
    };

    ops.remove = [this, lock, finish](const std::string& id) -> std::string {
        if (!m_project || m_ctx.playing) return "Stop the game first.";
        if (!assets::validPackageId(id)) return "That isn't a package.";
        const fs::path place = m_project->packagesDir() / id;
        std::error_code ec;
        m_commands.beginStep("Remove " + id);
        const bool there = fs::exists(fs::symlink_status(place, ec));
        if (there)
            if (const std::string error = m_commands.removeToStaging(place); !error.empty()) return finish(error, false);
        std::string none;
        const auto known = packaging::readPackageLock(m_project->root, none);
        const std::string error = finish(known && !known->contains(id) ? std::string() : lock([&](packaging::PackageLock& l) { l.erase(id); }), there);
        if (error.empty()) log::info("Removed the package {}", id);
        return error;
    };
}

void EditorApp::updatePackages() {
    m_packages->open(m_project ? m_project->root : fs::path());
    if (const u64 version = m_assets.isOpen() ? m_assets.version() : 0; version != m_packagesSeen) { // undo and other programs change files too
        m_packagesSeen = version;
        m_packages->refresh();
    }
}

// What packages and the project add to the editor (D-407): read again when their files change, and their panels and menus with them.
void EditorApp::updateExtensions() {
    m_extensions.update(m_timer.totalSeconds(), m_project ? m_project->root : fs::path(), m_assets.isOpen() ? m_assets.packages() : std::vector<assets::Package>{});
    if (m_extensionsSeen == m_extensions.version()) return;
    m_extensionsSeen = m_extensions.version();
    const auto info = [this](std::string_view id) -> const Extensions::PanelInfo* {
        for (const auto& x : m_extensions.all())
            for (const Extensions::PanelInfo& p : x->panels)
                if (p.id == id) return &p;
        return nullptr;
    };
    std::erase_if(m_panels, [&](const std::unique_ptr<Panel>& p) {
        if (!std::string_view(p->id()).starts_with("Ext.")) return false;
        if (p->open) m_prefs.extensionPanels.insert(p->id());
        else m_prefs.extensionPanels.erase(p->id());
        const Extensions::PanelInfo* now = info(p->id());
        return !now || now->title != p->title() || now->icon != p->icon();
    });
    for (const auto& x : m_extensions.all())
        for (const Extensions::PanelInfo& p : x->panels)
            if (std::ranges::none_of(m_panels, [&](const std::unique_ptr<Panel>& o) { return p.id == o->id(); })) {
                m_panels.push_back(std::make_unique<ExtensionPanel>(m_extensions, p.id, p.title, p.icon));
                // Open when it was, in the saved arrangement; else closed until Window has it opened.
                m_panels.back()->open = m_prefs.extensionPanels.contains(p.id);
            }
    if (std::ranges::none_of(m_extensions.tools(), [this](const Extensions::Tool* t) { return t->id == m_ctx.extensionTool; })) m_ctx.extensionTool.clear();
    rebuildMenus();
}

} // namespace ayana::editor
