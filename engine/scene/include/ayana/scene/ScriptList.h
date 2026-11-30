#pragma once

#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <optional>
#include <string>
#include <vector>

// The Scripts list (D-095): finding entries, merging prefab instances entry by entry, and converting the
// script components it replaces.

namespace ayana::scene {

ScriptEntry* findScript(Scripts& scripts, const Guid& id);
const ScriptEntry* findScript(const Scripts& scripts, const Guid& id);

// ---- Prefab instances ----
//
// An instance's list is stored and updated as what it changed from its prefab's list, so everything it
// left alone keeps following the prefab. Entries are matched by id and properties by name.

// What an instance changed in one of the prefab's entries. A value that is set is an override.
struct ScriptEntryChange {
    Guid id;
    // The script that was changed (language, path or className only), so the entry can be rebuilt if the
    // prefab no longer has it.
    ScriptEntry base;
    std::optional<ScriptLanguage> language;
    std::optional<std::string> path;
    std::optional<std::string> className;
    std::optional<bool> enabled;
    std::vector<ScriptProperty> properties;     // set to the instance's own value
    std::vector<std::string> removedProperties; // back to the script's default, though the prefab sets them

    // Whether anything is overridden (`base` doesn't count).
    bool empty() const {
        return !language && !path && !className && !enabled && properties.empty() && removedProperties.empty();
    }
};

// An entry the instance has and the prefab doesn't. It goes after the entry `after`; with no `after` it
// goes first when `first` is set, and last otherwise.
struct ScriptAddition {
    ScriptEntry entry;
    Guid after;
    bool first = false;
};

struct ScriptListDiff {
    std::vector<ScriptEntryChange> changed;
    std::vector<ScriptAddition> added;
    std::vector<Guid> removed;
    std::vector<Guid> order; // the instance's whole order, only if it moved entries; empty = the prefab's

    bool empty() const { return changed.empty() && added.empty() && removed.empty() && order.empty(); }
};

// What `mine` changed from `base`.
ScriptListDiff diffScripts(const Scripts& base, const Scripts& mine);
// `base` with those changes made to it. Anything the diff names that `base` no longer has is handled:
// a removal is ignored, and a changed entry comes back (at the end) with what is known about it.
Scripts applyScripts(const Scripts& base, const ScriptListDiff& diff);
// The prefab's list changed from `oldBase` to `newBase`: what the instance's list `mine` becomes.
Scripts mergeScripts(const Scripts& oldBase, const Scripts& newBase, const Scripts& mine);

// ---- The script components the list replaces ----

// The id given to the entry made from an old script component. It is the same everywhere, so a prefab and
// the overrides saved on its instances still match after both are converted.
Guid legacyScriptId(ScriptLanguage language);
// The old component's name ("LuaScript", "CSharpScript", "NativeScript") to its language.
std::optional<ScriptLanguage> legacyScriptLanguage(std::string_view componentName);
// Turns every LuaScript, CSharpScript and NativeScript into an entry of the object's Scripts list. They
// keep the order they ran in: Lua, then C#, then C++. Returns how many components were converted.
usize convertLegacyScripts(Scene& scene);

} // namespace ayana::scene
