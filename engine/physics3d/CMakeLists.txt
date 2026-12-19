# 3D physics (Jolt, private; TODO 2.8, D-252), behind scene::Physics3D. The target is always there, so that nobody who links it has
# to ask: with AYANA_PHYSICS_3D off, it's a few bytes that say there is none.
if(AYANA_PHYSICS_3D)
    add_library(ayana_physics3d STATIC src/PhysicsSystem3D.cpp src/Fracture.cpp)
    target_link_libraries(ayana_physics3d PRIVATE Jolt)
else()
    add_library(ayana_physics3d STATIC src/None.cpp)
endif()
add_library(ayana::physics3d ALIAS ayana_physics3d)
target_link_libraries(ayana_physics3d PUBLIC ayana::scene)
ayana_set_warnings(ayana_physics3d)
