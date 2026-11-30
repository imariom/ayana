#include "ayana/scene/ScriptList.h"

#include <algorithm>

namespace ayana::scene {

namespace {

usize indexOf(const std::vector<ScriptEntry>& entries, const Guid& id) {
    for (usize i = 0; i < entries.size(); ++i)
        if (entries[i].id == id) return i;
    return entries.size();
}

bool contains(const std::vector<Guid>& ids, const Guid& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

auto at(std::vector<ScriptEntry>& entries, usize i) { return entries.begin() + static_cast<std::ptrdiff_t>(i); }

ScriptEntry identityOf(const ScriptEntry& e) {
    ScriptEntry out;
    out.id = e.id;
    out.language = e.language;
    out.path = e.path;
    out.className = e.className;
    return out;
}

ScriptEntryChange diffEntry(const ScriptEntry& base, const ScriptEntry& mine) {
    ScriptEntryChange c;
    c.id = mine.id;
    c.base = identityOf(base);
    if (mine.language != base.language) c.language = mine.language;
    if (mine.path != base.path) c.path = mine.path;
    if (mine.className != base.className) c.className = mine.className;
    if (mine.enabled != base.enabled) c.enabled = mine.enabled;
    for (const ScriptProperty& p : mine.properties) {
        const ScriptProperty* b = base.findProperty(p.name);
        if (!b || !(*b == p)) c.properties.push_back(p);
    }
    for (const ScriptProperty& b : base.properties)
        if (!mine.findProperty(b.name)) c.removedProperties.push_back(b.name);
    return c;
}

void applyChange(ScriptEntry& e, const ScriptEntryChange& c) {
    if (c.language) e.language = *c.language;
    if (c.path) e.path = *c.path;
    if (c.className) e.className = *c.className;
    if (c.enabled) e.enabled = *c.enabled;
    std::erase_if(e.properties, [&](const ScriptProperty& p) {
        return std::find(c.removedProperties.begin(), c.removedProperties.end(), p.name) != c.removedProperties.end();
    });
    for (const ScriptProperty& p : c.properties) {
        const auto it = std::find_if(e.properties.begin(), e.properties.end(),
                                     [&](const ScriptProperty& q) { return q.name == p.name; });
        if (it != e.properties.end()) *it = p;
        else e.properties.push_back(p);
    }
}

// The ids of `list` that `other` has too, in `list`'s order.
std::vector<Guid> shared(const Scripts& list, const Scripts& other) {
    std::vector<Guid> out;
    for (const ScriptEntry& e : list.entries)
        if (findScript(other, e.id)) out.push_back(e.id);
    return out;
}

// `entries` in the order `order` gives. Entries it doesn't name (new in the prefab) stay after whatever
// came before them.
std::vector<ScriptEntry> reorder(const std::vector<ScriptEntry>& entries, const std::vector<Guid>& order) {
    std::vector<ScriptEntry> out;
    for (const Guid& id : order)
        if (const usize i = indexOf(entries, id); i < entries.size() && indexOf(out, id) == out.size())
            out.push_back(entries[i]);
    for (usize i = 0; i < entries.size(); ++i) {
        if (contains(order, entries[i].id)) continue;
        const usize where = i == 0 ? 0 : indexOf(out, entries[i - 1].id) + 1;
        out.insert(at(out, std::min(where, out.size())), entries[i]);
    }
    return out;
}

} // namespace

ScriptEntry* findScript(Scripts& scripts, const Guid& id) {
    const usize i = indexOf(scripts.entries, id);
    return i < scripts.entries.size() ? &scripts.entries[i] : nullptr;
}

const ScriptEntry* findScript(const Scripts& scripts, const Guid& id) {
    const usize i = indexOf(scripts.entries, id);
    return i < scripts.entries.size() ? &scripts.entries[i] : nullptr;
}

ScriptEntry makeScript(ScriptLanguage language, std::string source) {
    ScriptEntry e;
    e.id = Guid::generate();
    e.language = language;
    (language == ScriptLanguage::Lua ? e.path : e.className) = std::move(source);
    return e;
}

ScriptEntry& addScript(Scene& scene, EntityId id, ScriptEntry entry) {
    Scripts* list = scene.get<Scripts>(id);
    if (!list) list = &scene.set<Scripts>(id);
    if (entry.id.isNull() || findScript(*list, entry.id)) entry.id = Guid::generate();
    list->entries.push_back(std::move(entry));
    return list->entries.back();
}

ScriptEntry& addScript(Scene& scene, EntityId id, ScriptLanguage language, std::string source) {
    return addScript(scene, id, makeScript(language, std::move(source)));
}

bool removeScript(Scene& scene, EntityId id, const Guid& script) {
    Scripts* list = scene.get<Scripts>(id);
    if (!list) return false;
    const usize i = indexOf(list->entries, script);
    if (i == list->entries.size()) return false;
    list->entries.erase(at(list->entries, i));
    if (list->entries.empty()) scene.remove<Scripts>(id);
    return true;
}

bool moveScript(Scripts& scripts, const Guid& id, usize index) {
    const usize from = indexOf(scripts.entries, id);
    if (from == scripts.entries.size()) return false;
    index = std::min(index, scripts.entries.size() - 1);
    if (index == from) return false;
    ScriptEntry entry = std::move(scripts.entries[from]);
    scripts.entries.erase(at(scripts.entries, from));
    scripts.entries.insert(at(scripts.entries, index), std::move(entry));
    return true;
}

ScriptEntry* matchingScript(Scripts& other, const Scripts& from, const Guid& id) {
    const ScriptEntry* wanted = findScript(from, id);
    if (!wanted) return nullptr;
    const auto same = [&](const ScriptEntry& e) {
        return e.language == wanted->language && scriptSource(e) == scriptSource(*wanted);
    };
    if (ScriptEntry* e = findScript(other, id); e && same(*e)) return e;
    usize skip = 0;
    for (const ScriptEntry& e : from.entries) {
        if (e.id == id) break;
        if (same(e)) ++skip;
    }
    for (ScriptEntry& e : other.entries)
        if (same(e) && skip-- == 0) return &e;
    return nullptr;
}

usize ensureScriptIds(Scripts& scripts) {
    usize changed = 0;
    for (usize i = 0; i < scripts.entries.size(); ++i) {
        Guid& id = scripts.entries[i].id;
        if (id.isNull() || indexOf(scripts.entries, id) < i) {
            id = Guid::generate();
            ++changed;
        }
    }
    return changed;
}

ScriptListDiff diffScripts(const Scripts& base, const Scripts& mine) {
    ScriptListDiff diff;
    for (const ScriptEntry& b : base.entries)
        if (!findScript(mine, b.id)) diff.removed.push_back(b.id);
    const bool anyShared = !shared(mine, base).empty();
    for (usize i = 0; i < mine.entries.size(); ++i) {
        const ScriptEntry& e = mine.entries[i];
        if (const ScriptEntry* b = findScript(base, e.id)) {
            ScriptEntryChange change = diffEntry(*b, e);
            if (!change.empty()) diff.changed.push_back(std::move(change));
        } else if (i > 0) {
            diff.added.push_back({e, mine.entries[i - 1].id, false});
        } else {
            // "First" only means something next to the prefab's own entries.
            diff.added.push_back({e, {}, anyShared});
        }
    }
    if (shared(mine, base) != shared(base, mine))
        for (const ScriptEntry& e : mine.entries) diff.order.push_back(e.id);
    return diff;
}

Scripts applyScripts(const Scripts& base, const ScriptListDiff& diff) {
    Scripts out = base;
    std::erase_if(out.entries, [&](const ScriptEntry& e) { return contains(diff.removed, e.id); });

    std::vector<ScriptEntry> orphans; // changed here, removed from the prefab since
    for (const ScriptEntryChange& c : diff.changed) {
        if (ScriptEntry* e = findScript(out, c.id)) {
            applyChange(*e, c);
        } else if (!findScript(base, c.id) && !c.empty()) {
            ScriptEntry e2 = c.base;
            e2.id = c.id;
            applyChange(e2, c);
            orphans.push_back(std::move(e2));
        }
    }

    for (const ScriptAddition& a : diff.added) {
        if (ScriptEntry* e = findScript(out, a.entry.id)) { // the prefab has it now: this one's own wins
            *e = a.entry;
            continue;
        }
        usize where = out.entries.size();
        if (!a.after.isNull()) {
            if (const usize i = indexOf(out.entries, a.after); i < out.entries.size()) where = i + 1;
        } else if (a.first) {
            where = 0;
        }
        out.entries.insert(at(out.entries, where), a.entry);
    }

    for (ScriptEntry& e : orphans) out.entries.push_back(std::move(e));
    if (!diff.order.empty()) out.entries = reorder(out.entries, diff.order);
    return out;
}

Scripts mergeScripts(const Scripts& oldBase, const Scripts& newBase, const Scripts& mine) {
    return applyScripts(newBase, diffScripts(oldBase, mine));
}

// ---- The old components ----

Guid legacyScriptId(ScriptLanguage language) {
    // "ayana" and a number no random Guid has (they all carry the version 4 bits).
    return {0x6179616e61000000ull, static_cast<u64>(language) + 1};
}

std::optional<ScriptLanguage> legacyScriptLanguage(std::string_view componentName) {
    if (componentName == "LuaScript") return ScriptLanguage::Lua;
    if (componentName == "CSharpScript") return ScriptLanguage::CSharp;
    if (componentName == "NativeScript") return ScriptLanguage::Cpp;
    return std::nullopt;
}

usize convertLegacyScripts(Scene& scene) {
    usize converted = 0;
    for (const EntityId id : scene.all()) {
        std::vector<ScriptEntry> made;
        auto take = [&](ScriptLanguage language, const std::string& path, const std::string& className, bool enabled,
                        const std::vector<ScriptProperty>& properties) {
            made.push_back({legacyScriptId(language), language, path, className, enabled, properties});
        };
        if (const LuaScript* s = scene.get<LuaScript>(id))
            take(ScriptLanguage::Lua, s->path, {}, s->enabled, s->properties);
        if (const CSharpScript* s = scene.get<CSharpScript>(id))
            take(ScriptLanguage::CSharp, {}, s->className, s->enabled, s->properties);
        if (const NativeScript* s = scene.get<NativeScript>(id))
            take(ScriptLanguage::Cpp, {}, s->className, s->enabled, s->properties);
        if (made.empty()) continue;
        converted += made.size();

        Scripts list = scene.get<Scripts>(id) ? *scene.get<Scripts>(id) : Scripts{};
        for (ScriptEntry& e : made) {
            if (ScriptEntry* existing = findScript(list, e.id)) {
                *existing = std::move(e);
                continue;
            }
            // Where it ran: before the first script of a later language.
            const auto later = std::find_if(list.entries.begin(), list.entries.end(),
                                            [&](const ScriptEntry& o) { return o.language > e.language; });
            list.entries.insert(later, std::move(e));
        }
        scene.set(id, std::move(list));
        scene.remove<LuaScript>(id);
        scene.remove<CSharpScript>(id);
        scene.remove<NativeScript>(id);
    }
    return converted;
}

} // namespace ayana::scene
