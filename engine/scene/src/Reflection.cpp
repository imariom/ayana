#include "ayana/scene/Components.h"

#include <ayana/core/Log.h>
#include <ayana/generated/reflect_physics.h>
#include <ayana/generated/reflect_render.h>
#include <ayana/generated/reflect_scene.h>
#include <ayana/reflect/Registry.h>

namespace ayana::scene {

void registerReflection() {
    static const bool done = [] {
        reflect::Registry& r = reflect::registry();
        reflect::generated::register_render(r);
        reflect::generated::register_physics(r);
        reflect::generated::register_scene(r);
        for (const std::string& problem : r.validate()) log::error("Reflection: {}", problem);
        return true;
    }();
    (void)done;
}

} // namespace ayana::scene
