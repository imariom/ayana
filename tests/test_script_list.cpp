// The Scripts list (D-095): merging prefab instances entry by entry, scene files, the conversion of the
// old script components, asset renames and undo.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneDelta.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/ScriptList.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

ScriptProperty number(const char* name, double value) {
    ScriptProperty p;
    p.name = name;
    p.number = value;
    return p;
}

ScriptEntry lua(const char* path, Guid id = Guid::generate()) {
    ScriptEntry e;
    e.id = id;
    e.path = path;
    return e;
}

ScriptEntry csharp(const char* className, Guid id = Guid::generate()) {
    ScriptEntry e;
    e.id = id;
    e.language = ScriptLanguage::CSharp;
    e.className = className;
    return e;
}

// "Health Mover(off)": the scripts in order.
std::string list(const Scripts& s) {
    std::string out;
    for (const ScriptEntry& e : s.entries) {
        if (!out.empty()) out += ' ';
        out += e.language == ScriptLanguage::Lua ? e.path : e.className;
        if (!e.enabled) out += "(off)";
    }
    return out;
}

double value(const Scripts& s, const Guid& id, const char* property) {
    const ScriptEntry* e = findScript(s, id);
    const ScriptProperty* p = e ? e->findProperty(property) : nullptr;
    return p ? p->number : -1.0;
}

struct Project {
    std::filesystem::path dir;
    assets::AssetDatabase db;
    Project() {
        dir = std::filesystem::temp_directory_path() / ("ayana-scripts-test-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(dir);
        REQUIRE(db.open(dir));
    }
    ~Project() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;
    void save(const Scene& prefab, const char* path) {
        std::string error;
        REQUIRE_MESSAGE(saveSceneFile(prefab, db.absolutePath(path), &error, &db), error);
        db.refresh();
    }
};

Scene load(const std::string& text, PrefabLibrary& lib, const assets::AssetDatabase* db) {
    std::string error;
    std::vector<std::string> warnings;
    std::optional<Scene> s = readScene(text, &error, db, &warnings, &lib);
    REQUIRE_MESSAGE(s, error);
    for (const std::string& w : warnings) MESSAGE(w);
    CHECK(warnings.empty());
    return std::move(*s);
}

// A one-object prefab whose object has these scripts.
Scene prefabWith(std::vector<ScriptEntry> entries, Guid source) {
    Scene prefab("P");
    const EntityId e = prefab.create("Object", kNoEntity, source);
    prefab.set(e, Scripts{std::move(entries)});
    return prefab;
}

const Scripts& scriptsOf(const Scene& s, const Guid& guid) {
    const Scripts* c = s.get<Scripts>(s.find(guid));
    REQUIRE(c);
    return *c;
}

} // namespace

TEST_CASE("script list: an instance keeps what it changed and follows the prefab for the rest") {
    const ScriptEntry health = csharp("Health"), mover = csharp("Mover"), sound = csharp("Sound");
    Scripts oldBase{{health, mover}};
    oldBase.entries[0].properties = {number("max", 100), number("regen", 1)};

    // The instance changes one property and one flag, and adds a script of its own.
    Scripts mine = oldBase;
    mine.entries[0].properties[0].number = 250;
    mine.entries[1].enabled = false;
    const ScriptEntry own = lua("Scripts/own.lua");
    mine.entries.push_back(own);

    const ScriptListDiff diff = diffScripts(oldBase, mine);
    CHECK(diff.changed.size() == 2);
    CHECK(diff.added.size() == 1);
    CHECK(diff.removed.empty());
    CHECK(diff.order.empty());
    CHECK(list(applyScripts(oldBase, diff)) == list(mine));

    // The prefab changes the other property and adds a script.
    Scripts newBase = oldBase;
    newBase.entries[0].properties = {number("max", 120), number("regen", 5), number("armor", 2)};
    newBase.entries.insert(newBase.entries.begin() + 1, sound);

    const Scripts merged = mergeScripts(oldBase, newBase, mine);
    CHECK(list(merged) == "Health Sound Mover(off) Scripts/own.lua");
    CHECK(value(merged, health.id, "max") == 250);  // the instance's
    CHECK(value(merged, health.id, "regen") == 5);  // the prefab's
    CHECK(value(merged, health.id, "armor") == 2);  // new in the prefab
    CHECK(diffScripts(newBase, newBase).empty());
}

TEST_CASE("script list: removing, reordering and resetting") {
    const ScriptEntry a = csharp("A"), b = csharp("B"), c = csharp("C"), d = csharp("D");
    Scripts base{{a, b, c}};
    base.entries[2].properties = {number("speed", 3)};

    SUBCASE("a removed script stays removed") {
        const Scripts mine{{base.entries[0], base.entries[2]}};
        const Scripts merged = mergeScripts(base, Scripts{{a, b, base.entries[2], d}}, mine);
        CHECK(list(merged) == "A C D");
    }
    SUBCASE("a script the prefab removes goes, unless the instance changed it") {
        CHECK(list(mergeScripts(base, Scripts{{a, base.entries[2]}}, base)) == "A C");
        Scripts mine = base;
        mine.entries[1].enabled = false;
        CHECK(list(mergeScripts(base, Scripts{{a, base.entries[2]}}, mine)) == "A C B(off)");
    }
    SUBCASE("the instance's order holds, and new prefab scripts keep their neighbour") {
        const Scripts mine{{base.entries[2], base.entries[0], base.entries[1]}};
        const ScriptListDiff diff = diffScripts(base, mine);
        CHECK(diff.order.size() == 3);
        CHECK(diff.changed.empty());
        CHECK(list(applyScripts(base, diff)) == "C A B");
        CHECK(list(mergeScripts(base, Scripts{{a, d, b, base.entries[2]}}, mine)) == "C A D B");
    }
    SUBCASE("without a reorder, the prefab's new order is followed") {
        Scripts mine = base;
        mine.entries[0].enabled = false;
        CHECK(list(mergeScripts(base, Scripts{{base.entries[2], b, a}}, mine)) == "C B A(off)");
    }
    SUBCASE("a property reset to the script's default stays reset") {
        Scripts mine = base;
        mine.entries[2].properties.clear();
        const ScriptListDiff diff = diffScripts(base, mine);
        REQUIRE(diff.changed.size() == 1);
        CHECK(diff.changed[0].removedProperties == std::vector<std::string>{"speed"});
        Scripts newBase = base;
        newBase.entries[2].properties[0].number = 9;
        CHECK(value(mergeScripts(base, newBase, mine), c.id, "speed") == -1.0);
    }
    SUBCASE("where an added script goes") {
        const ScriptEntry x = lua("x"), y = lua("y");
        const Scripts first{{x, a, y, b, c}};
        CHECK(list(applyScripts(base, diffScripts(base, first))) == "x A y B C");
        // Added where the prefab had nothing: it stays after whatever the prefab adds later.
        CHECK(list(mergeScripts(Scripts{}, base, Scripts{{x, y}})) == "A B C x y");
    }
    SUBCASE("the same entry added by both is one entry, the instance's") {
        Scripts mine = base;
        mine.entries.push_back(d);
        mine.entries.back().enabled = false;
        Scripts newBase = base;
        newBase.entries.push_back(d);
        CHECK(list(mergeScripts(base, newBase, mine)) == "A B C D(off)");
    }
}

TEST_CASE("script list: scene files save an instance's scripts as changes to the prefab's") {
    Project p;
    const Guid source = Guid::generate();
    ScriptEntry health = csharp("Health"), mover = lua("Scripts/mover.lua"), extra = csharp("Extra");
    health.properties = {number("max", 100), number("regen", 1)};
    p.save(prefabWith({health, mover}, source), "enemy.prefab");

    PrefabLibrary lib(&p.db);
    const Scene* prefab = lib.get("enemy.prefab");
    REQUIRE(prefab);
    Scene scene("Level");
    const EntityId untouched = instantiatePrefab(scene, *prefab, "enemy.prefab", kNoEntity);
    const EntityId changed = instantiatePrefab(scene, *prefab, "enemy.prefab", kNoEntity);
    const Guid untouchedGuid = scene.guid(untouched), changedGuid = scene.guid(changed);
    {
        Scripts& s = *scene.get<Scripts>(changed);
        s.entries[0].properties[0].number = 500;
        s.entries[0].properties.pop_back(); // regen back to the script's default
        s.entries[1].enabled = false;
        ScriptEntry own = csharp("Boss");
        own.properties = {number("phase", 2)};
        s.entries.insert(s.entries.begin(), own);
        std::swap(s.entries[1], s.entries[2]);
    }
    const Scripts expected = *scene.get<Scripts>(changed);

    const std::string text = writeScene(scene, &p.db, &lib);
    CHECK(text.find("entries [") == std::string::npos); // never the whole list
    CHECK(text.find("changed [") != std::string::npos);
    CHECK(text.find("order [") != std::string::npos);

    const Scene again = load(text, lib, &p.db);
    CHECK(list(scriptsOf(again, changedGuid)) == list(expected));
    CHECK(value(scriptsOf(again, changedGuid), health.id, "max") == 500);
    CHECK(value(scriptsOf(again, changedGuid), health.id, "regen") == -1.0);
    CHECK(list(scriptsOf(again, untouchedGuid)) == "Health Scripts/mover.lua");
    CHECK(writeScene(again, &p.db, &lib) == text); // saving again changes nothing

    SUBCASE("a script added to the prefab later reaches both") {
        Scene next = prefabWith({health, mover, extra}, source);
        p.save(next, "enemy.prefab");
        lib.forget("enemy.prefab");
        const Scene later = load(text, lib, &p.db);
        CHECK(list(scriptsOf(later, untouchedGuid)) == "Health Scripts/mover.lua Extra");
        CHECK(list(scriptsOf(later, changedGuid)) == "Boss Scripts/mover.lua(off) Extra Health");
        CHECK(value(scriptsOf(later, changedGuid), health.id, "max") == 500);
    }
    SUBCASE("a changed script the prefab has dropped comes back as it was changed") {
        p.save(prefabWith({extra}, source), "enemy.prefab");
        lib.forget("enemy.prefab");
        const Scene later = load(text, lib, &p.db);
        const Scripts& s = scriptsOf(later, changedGuid);
        CHECK(findScript(s, health.id));
        CHECK(value(s, health.id, "max") == 500);
        REQUIRE(findScript(s, mover.id));
        CHECK(findScript(s, mover.id)->path == "Scripts/mover.lua");
        CHECK_FALSE(findScript(s, mover.id)->enabled);
        CHECK(list(scriptsOf(later, untouchedGuid)) == "Extra");
    }
    SUBCASE("removed scripts, even all of them") {
        scene.get<Scripts>(untouched)->entries.clear();
        const std::string emptied = writeScene(scene, &p.db, &lib);
        CHECK(list(scriptsOf(load(emptied, lib, &p.db), untouchedGuid)).empty());
        scene.remove<Scripts>(untouched);
        CHECK(writeScene(scene, &p.db, &lib) == emptied); // no component is the same as an empty list
    }
}

TEST_CASE("script list: live prefab updates merge scripts, and instances without the component get them") {
    const Guid source = Guid::generate();
    const ScriptEntry a = csharp("A"), b = csharp("B");
    Scene oldPrefab = prefabWith({a}, source);
    Scene bare("P");
    bare.create("Object", kNoEntity, source);

    Scene scene("Level");
    const EntityId one = instantiatePrefab(scene, oldPrefab, "p.prefab", kNoEntity);
    scene.get<Scripts>(one)->entries[0].enabled = false;
    updatePrefabInstances(scene, "p.prefab", oldPrefab, prefabWith({a, b}, source));
    CHECK(list(*scene.get<Scripts>(one)) == "A(off) B");

    const EntityId two = instantiatePrefab(scene, bare, "q.prefab", kNoEntity);
    updatePrefabInstances(scene, "q.prefab", bare, oldPrefab);
    REQUIRE(scene.get<Scripts>(two));
    CHECK(list(*scene.get<Scripts>(two)) == "A");
    updatePrefabInstances(scene, "q.prefab", oldPrefab, bare); // gone from the prefab: gone here
    CHECK_FALSE(scene.get<Scripts>(two));
}

TEST_CASE("script list: the old components become entries in the order they ran") {
    Scene s;
    const EntityId all = s.create("All");
    s.set(all, NativeScript{"Engine", true, {number("rpm", 3)}});
    s.set(all, CSharpScript{"Health", false, {}});
    s.set(all, LuaScript{"Scripts/a.lua", true, {number("speed", 2)}});
    const EntityId none = s.create("None");

    CHECK(convertLegacyScripts(s) == 3);
    CHECK_FALSE(s.has<LuaScript>(all));
    CHECK_FALSE(s.has<CSharpScript>(all));
    CHECK_FALSE(s.has<NativeScript>(all));
    CHECK_FALSE(s.has<Scripts>(none));
    const Scripts& made = *s.get<Scripts>(all);
    CHECK(list(made) == "Scripts/a.lua Health(off) Engine");
    CHECK(value(made, legacyScriptId(ScriptLanguage::Lua), "speed") == 2);
    CHECK(value(made, legacyScriptId(ScriptLanguage::Cpp), "rpm") == 3);
    CHECK(convertLegacyScripts(s) == 0);

    // A component converted onto an existing list goes where it ran.
    s.get<Scripts>(all)->entries.erase(s.get<Scripts>(all)->entries.begin());
    s.set(all, LuaScript{"Scripts/b.lua", true});
    convertLegacyScripts(s);
    CHECK(list(*s.get<Scripts>(all)) == "Scripts/b.lua Health(off) Engine");
}

TEST_CASE("script list: files saved with the old components load as lists, prefab overrides included") {
    Project p;
    // A prefab and a scene as they were saved before the list: four instances, with the old per-component
    // overrides (a partial one, a removed component and an added one).
    {
        std::ofstream(p.dir / "p.prefab") << R"(ayana-scene 2
name "P"
entity 000000000000000000000000000000a1 {
  EntityInfo { name "Object" }
  CSharpScript {
    className "Health"
    enabled true
    properties []
  }
  LuaScript {
    path "Scripts/a.lua"
    enabled true
    properties [
      { name "speed" type Number number 1 }
    ]
  }
}
)";
        p.db.refresh();
    }
    const std::string text = R"(ayana-scene 2
name "Level"
entity 00000000000000000000000000000001 {
  prefab "p.prefab"
  source 000000000000000000000000000000a1
}
entity 00000000000000000000000000000002 {
  prefab "p.prefab"
  source 000000000000000000000000000000a1
  LuaScript { properties [ { name "speed" type Number number 7 } ] }
  CSharpScript { enabled false }
}
entity 00000000000000000000000000000003 {
  prefab "p.prefab"
  source 000000000000000000000000000000a1
  removedComponent LuaScript
}
entity 00000000000000000000000000000004 {
  prefab "p.prefab"
  source 000000000000000000000000000000a1
  NativeScript { className "Engine" enabled true properties [] }
}
entity 00000000000000000000000000000005 {
  EntityInfo { name "Plain" }
  CSharpScript { className "Door" enabled false properties [] }
}
)";
    const Guid plain{0, 1}, edited{0, 2}, dropped{0, 3}, extended{0, 4}, alone{0, 5};

    PrefabLibrary lib(&p.db);
    const Scene scene = load(text, lib, &p.db);
    CHECK(list(scriptsOf(scene, plain)) == "Scripts/a.lua Health");
    CHECK(list(scriptsOf(scene, edited)) == "Scripts/a.lua Health(off)");
    CHECK(value(scriptsOf(scene, edited), legacyScriptId(ScriptLanguage::Lua), "speed") == 7);
    CHECK(list(scriptsOf(scene, dropped)) == "Health");
    CHECK(list(scriptsOf(scene, extended)) == "Scripts/a.lua Health Engine");
    CHECK(list(scriptsOf(scene, alone)) == "Door(off)");
    for (const EntityId e : scene.all()) {
        CHECK_FALSE(scene.has<LuaScript>(e));
        CHECK_FALSE(scene.has<CSharpScript>(e));
        CHECK_FALSE(scene.has<NativeScript>(e));
    }
    // Written in the new form from now on.
    const std::string saved = writeScene(scene, &p.db, &lib);
    CHECK(saved.find("LuaScript") == std::string::npos);
    CHECK(saved.find("CSharpScript") == std::string::npos);
    CHECK(saved.find("NativeScript") == std::string::npos);
    CHECK(list(scriptsOf(load(saved, lib, &p.db), edited)) == "Scripts/a.lua Health(off)");
}

TEST_CASE("script list: adding, removing, moving and matching entries") {
    Scene s;
    const EntityId a = s.create("A"), b = s.create("B");
    const Guid first = addScript(s, a, ScriptLanguage::CSharp, "Health").id;
    const Guid mover = addScript(s, a, ScriptLanguage::Lua, "Scripts/m.lua").id;
    const Guid second = addScript(s, a, ScriptLanguage::CSharp, "Health").id;
    CHECK(first != second);
    // Adding an entry whose id is taken gives it a new one.
    CHECK(addScript(s, a, *findScript(*s.get<Scripts>(a), mover)).id != mover);
    CHECK(removeScript(s, a, s.get<Scripts>(a)->entries.back().id));
    CHECK(moveScript(*s.get<Scripts>(a), mover, 0));
    CHECK_FALSE(moveScript(*s.get<Scripts>(a), mover, 0));
    CHECK(moveScript(*s.get<Scripts>(a), first, 99));
    CHECK(list(*s.get<Scripts>(a)) == "Scripts/m.lua Health Health");

    // Another object with the same scripts under other ids: matched by script, the second to the second.
    addScript(s, b, ScriptLanguage::CSharp, "Health");
    const Guid other = addScript(s, b, ScriptLanguage::CSharp, "Health").id;
    Scripts& mine = *s.get<Scripts>(a);
    CHECK(matchingScript(*s.get<Scripts>(b), mine, mine.entries[2].id)->id == other); // the second Health here
    CHECK(matchingScript(*s.get<Scripts>(b), mine, mine.entries[1].id)->id != other); // and the first
    CHECK_FALSE(matchingScript(*s.get<Scripts>(b), mine, mover));

    Scripts copies{{lua("x", first), lua("y", first), lua("z", Guid{})}};
    CHECK(ensureScriptIds(copies) == 2);
    CHECK(copies.entries[0].id == first);
    CHECK(copies.entries[1].id != first);
    CHECK_FALSE(copies.entries[2].id.isNull());

    CHECK(removeScript(s, b, other));
    CHECK(removeScript(s, b, s.get<Scripts>(b)->entries[0].id));
    CHECK_FALSE(s.has<Scripts>(b)); // the component goes with the last one
    CHECK_FALSE(removeScript(s, b, other));
}

TEST_CASE("script list: plain objects, renamed script files and undo") {
    Scene s;
    const EntityId e = s.create("Object");
    ScriptEntry a = lua("Scripts/a.lua"), b = csharp("B");
    a.properties = {number("speed", 4)};
    s.set(e, Scripts{{a, b}});

    PrefabLibrary lib(nullptr);
    const std::string text = writeScene(s);
    CHECK(text.find("entries [") != std::string::npos);
    const Scene again = load(text, lib, nullptr);
    CHECK(list(scriptsOf(again, s.guid(e))) == "Scripts/a.lua B");
    CHECK(findScript(scriptsOf(again, s.guid(e)), a.id));
    CHECK(value(scriptsOf(again, s.guid(e)), a.id, "speed") == 4);

    CHECK(renameAssetReferences(s, "Scripts/a.lua", "Scripts/z.lua") == 1);
    CHECK(list(*s.get<Scripts>(e)) == "Scripts/z.lua B");

    // Each change to the list is one undo step like any other.
    const Scene before = s;
    Scripts& edit = *s.get<Scripts>(e);
    std::swap(edit.entries[0], edit.entries[1]);
    edit.entries.push_back(csharp("C"));
    const SceneDelta delta = diffScenes(before, s);
    REQUIRE_FALSE(delta.empty());
    applyStates(s, delta.before);
    CHECK(list(*s.get<Scripts>(e)) == "Scripts/z.lua B");
    applyStates(s, delta.after);
    CHECK(list(*s.get<Scripts>(e)) == "B Scripts/z.lua C");
}
