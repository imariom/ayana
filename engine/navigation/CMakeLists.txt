# Navigation meshes and crowds (TODO 3.9, D-264), behind engine/scene's Navigation.h: no Recast type leaks. With AYANA_NAVIGATION off, it's a few
# bytes that say there is none.
if(AYANA_NAVIGATION)
    add_library(ayana_navigation STATIC src/NavigationSystem.cpp src/NavMesh.cpp)
    target_link_libraries(ayana_navigation PRIVATE recastnavigation)
else()
    add_library(ayana_navigation STATIC src/NavigationSystem.cpp src/None.cpp)
endif()
add_library(ayana::navigation ALIAS ayana_navigation)
target_link_libraries(ayana_navigation PUBLIC ayana::scene PRIVATE ayana::physics3d)
ayana_set_warnings(ayana_navigation)
