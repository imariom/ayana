#include "References.h"

#include "EditorContext.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/Components.h>

#include <filesystem>
#include <optional>
#include <utility>

namespace ayana::editor {

namespace {

using reflect::Kind;

template <class Matches>
bool contains(const reflect::TypeDesc& t, void* value, const Matches& matches) {
    if (matches(t, value)) return true;
    if (t.kind == Kind::Struct) {
        if (const reflect::TypeInfo* s = reflect::registry().find(t.type))
            for (const reflect::FieldInfo& f : s->fields)
                if (contains(*f.type, f.get(value), matches)) return true;
    } else if (t.kind == Kind::Vector) {
        for (usize i = 0; i < t.vector.size(value); ++i)
            if (contains(*t.element, t.vector.at(value, i), matches)) return true;
    }
    return false;
}

template <class Matches>
std::vector<scene::EntityId> find(scene::Scene& scene, const Matches& matches) {
    std::vector<scene::EntityId> out;
    for (const scene::EntityId e : scene.all())
        for (const reflect::TypeInfo* t : reflect::registry().components()) {
            // An object's name, tag and place in the tree aren't references.
            if (t->id == reflect::typeId<scene::EntityInfo>() || t->name == "Hierarchy") continue;
            void* component = t->component->get(scene.world(), e);
            bool found = false;
            if (component)
                for (const reflect::FieldInfo& f : t->fields) found = found || contains(*f.type, f.get(component), matches);
            if (found) {
                out.push_back(e);
                break;
            }
        }
    return out;
}

} // namespace

std::vector<scene::EntityId> objectsUsing(const EditorContext& ctx, const std::string& assetPath) {
    if (assetPath.empty() || !ctx.scene) return {};
    const std::filesystem::path file(assetPath);
    std::optional<std::pair<scene::ScriptLanguage, std::string>> runs;
    if (file.extension() == ".flow" && ctx.flow.script) runs = ctx.flow.script(assetPath);
    else if (file.extension() == ".cs") runs = std::pair(scene::ScriptLanguage::CSharp, file.stem().string());
    else if (file.extension() == ".cpp") runs = std::pair(scene::ScriptLanguage::Cpp, file.stem().string());
    return find(*ctx.scene, [&](const reflect::TypeDesc& t, void* v) {
        if (runs && t.kind == Kind::Struct && t.type == reflect::typeId<scene::ScriptEntry>()) {
            const auto& entry = *static_cast<const scene::ScriptEntry*>(v);
            if (entry.language == runs->first && (runs->first == scene::ScriptLanguage::Lua ? entry.path : entry.className) == runs->second) return true;
        }
        return t.kind == Kind::String && *static_cast<std::string*>(v) == assetPath;
    });
}

std::vector<scene::EntityId> objectsPointingTo(scene::Scene& scene, scene::EntityId target) {
    if (!scene.exists(target)) return {};
    return find(scene, [&](const reflect::TypeDesc& t, void* v) { return t.kind == Kind::Entity && *static_cast<scene::EntityId*>(v) == target; });
}

} // namespace ayana::editor
