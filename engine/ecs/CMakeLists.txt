# Entity-component system (D-028): sparse-set pools, index + generation
# handles, a persistent Guid per entity. Depends only on core.
add_library(ayana_ecs STATIC src/World.cpp)
add_library(ayana::ecs ALIAS ayana_ecs)
target_include_directories(ayana_ecs PUBLIC include)
target_link_libraries(ayana_ecs PUBLIC ayana::core)
ayana_set_warnings(ayana_ecs)
