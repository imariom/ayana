add_executable(ayana-player main.cpp)
target_link_libraries(ayana-player PRIVATE ayana::core ayana::platform ayana::rhi)
ayana_link_backends(ayana-player)
ayana_set_warnings(ayana-player)
