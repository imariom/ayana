# Engine modules, in dependency order:
#   core -> ecs (core only); core, math, ecs -> reflect
#   core -> math -> assets -> audio -> physics -> platform -> rhi -> render -> scene -> physics3d, navigation, scripting
add_subdirectory(core)
add_subdirectory(ecs)
add_subdirectory(math)
add_subdirectory(reflect)
add_subdirectory(assets)
add_subdirectory(audio)
add_subdirectory(physics)
add_subdirectory(platform)
add_subdirectory(rhi)
if(AYANA_BUILD_RENDERER)
    add_subdirectory(render)
    add_subdirectory(scene)
    add_subdirectory(physics3d)
    add_subdirectory(navigation)
    add_subdirectory(scripting)
endif()
