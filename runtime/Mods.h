#pragma once

// Players' mods (TODO 7.2 e, D-408), for a game whose project allows them.

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Mods.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>
#include <ayana/core/Types.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scripting/Api.h>
#include <ayana/scripting/ScriptSystem.h>

#include <filesystem>
#include <string>
#include <vector>

namespace ayana::runtime {

class GameMods {
public:
    // Once the game's assets are open. `folder` empty: this run has none; `asked`: it was named with --mods.
    void open(const assets::Project& project, const std::filesystem::path& folder, assets::AssetDatabase& database, bool asked) {
        if (folder.empty()) return;
        if (!project.mods) {
            if (asked) log::warn("--mods: this game doesn't allow mods (Project Settings > Game > Allow mods)");
            return;
        }
        m_mods.open(folder, versionString());
        database.addMods(m_mods.used());
        m_database = &database;
    }
    // An object with each mod's Scripts/main.lua, which stays when another scene is loaded. Before and after startScripts().
    void addTo(scene::Scene& scene) {
        m_started.clear();
        if (!m_database) return;
        for (const assets::Package& mod : m_mods.used()) {
            const std::string script = "Mods/" + mod.id + "/Scripts/main.lua";
            if (!m_database->find(script)) continue;
            const scene::EntityId e = scene.create("Mod " + mod.name);
            scene::addScript(scene, e, scene::ScriptLanguage::Lua, script);
            m_started.push_back(e);
        }
    }
    void keep(scripting::ScriptSystem& scripts) const {
        for (const scene::EntityId e : m_started) scripting::api::entity_set_keep_on_load(scripts.context(), e, true);
    }
    assets::Mods* list() { return m_database ? &m_mods : nullptr; }

private:
    assets::Mods m_mods;
    assets::AssetDatabase* m_database = nullptr;
    std::vector<scene::EntityId> m_started;
};

} // namespace ayana::runtime
