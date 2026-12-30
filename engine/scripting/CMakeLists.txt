add_library(ayana_scripting STATIC src/Analytics.cpp src/Api.cpp src/ApiAi.cpp src/ApiNet.cpp src/BehaviourRuntime.cpp src/Json.cpp src/LuaAi.cpp src/LuaNet.cpp src/LuaSave.cpp src/NativeModule.cpp src/Online.cpp src/SaveData.cpp
            src/ScriptProperties.cpp src/ScriptSystem.cpp src/ShaderCompiler.cpp)
add_library(ayana::scripting ALIAS ayana_scripting)
target_include_directories(ayana_scripting PUBLIC include)
target_link_libraries(ayana_scripting PUBLIC ayana::scene ayana::multiplayer ayana::navigation ayana::platform ayana::audio PRIVATE ayana::http Luau.VM Luau.Compiler Luau.Ast ${CMAKE_DL_LIBS})
ayana_set_warnings(ayana_scripting)
# Where a source tree has slangc and the engine's shaders, for the projects' own (D-354); an installed copy has its own.
set_source_files_properties(src/ShaderCompiler.cpp PROPERTIES COMPILE_DEFINITIONS "AYANA_SLANGC=\"${AYANA_SLANGC}\";AYANA_DXC=\"${AYANA_DXC}\";AYANA_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
# The script API (Api.h) is described in the reflection manifest (D-053); RaycastHit is a reflected struct.
ayana_reflect(ayana_scripting NAME scripting HEADERS include/ayana/scripting/Api.h)
if(AYANA_ENABLE_DOTNET)
    add_subdirectory(dotnet)
endif()
