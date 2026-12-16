# 2D physics (Box2D v3, private). Future: 3D physics with Jolt (M4).
add_library(ayana_physics STATIC src/Character.cpp src/Polygon.cpp src/World2D.cpp)
add_library(ayana::physics ALIAS ayana_physics)
target_include_directories(ayana_physics PUBLIC include)
target_link_libraries(ayana_physics PUBLIC ayana::core ayana::math ayana::reflect PRIVATE box2d)
ayana_set_warnings(ayana_physics)

ayana_reflect(ayana_physics NAME physics HEADERS include/ayana/physics/World2D.h)
