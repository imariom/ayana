# Engine modules, in dependency order:
#   core -> math -> assets -> physics -> platform -> rhi -> render -> scene
add_subdirectory(core)
add_subdirectory(math)
add_subdirectory(assets)
add_subdirectory(physics)
add_subdirectory(platform)
add_subdirectory(rhi)
if(AYANA_BUILD_RENDERER)
    add_subdirectory(render)
    add_subdirectory(scene)
endif()
