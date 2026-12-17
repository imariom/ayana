add_library(ayana_scripting STATIC src/Api.cpp src/BehaviourRuntime.cpp src/Json.cpp src/LuaSave.cpp src/NativeModule.cpp src/SaveData.cpp
            src/ScriptProperties.cpp src/ScriptSystem.cpp)
add_library(ayana::scripting ALIAS ayana_scripting)
target_include_directories(ayana_scripting PUBLIC include)
target_link_libraries(ayana_scripting PUBLIC ayana::scene ayana::navigation ayana::platform ayana::audio PRIVATE Luau.VM Luau.Compiler Luau.Ast ${CMAKE_DL_LIBS})
ayana_set_warnings(ayana_scripting)
# The script API (Api.h) is described in the reflection manifest (D-053); RaycastHit is a reflected struct.
ayana_reflect(ayana_scripting NAME scripting HEADERS include/ayana/scripting/Api.h)
if(AYANA_ENABLE_DOTNET)
    add_subdirectory(dotnet)
endif()
