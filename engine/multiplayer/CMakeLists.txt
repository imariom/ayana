# A scene that several players share (TODO 7.1, D-399): what engine/net's sessions carry. Without a session it does nothing.
add_library(ayana_multiplayer STATIC src/SharedScene.cpp src/Values.cpp)
add_library(ayana::multiplayer ALIAS ayana_multiplayer)
target_include_directories(ayana_multiplayer PUBLIC include PRIVATE src)
target_link_libraries(ayana_multiplayer PUBLIC ayana::scene ayana::network)
ayana_set_warnings(ayana_multiplayer)
