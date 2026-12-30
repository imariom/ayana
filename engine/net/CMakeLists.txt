# Multiplayer's connection (TODO 7.1, D-398) on GameNetworkingSockets, of which nothing leaks. With AYANA_NETWORK off, a few bytes that say
# there is none.
add_library(ayana_network STATIC src/Session.cpp $<IF:$<BOOL:${AYANA_NETWORK}>,src/Transport.cpp,src/None.cpp>)
add_library(ayana::network ALIAS ayana_network)
target_include_directories(ayana_network PUBLIC include PRIVATE src)
target_link_libraries(ayana_network PUBLIC ayana::core)
if(AYANA_NETWORK)
    find_package(Threads REQUIRED)
    target_link_libraries(ayana_network PRIVATE ayana_gns Threads::Threads)
endif()
ayana_set_warnings(ayana_network)
