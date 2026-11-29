# Script bindings generated from the reflection manifest (D-054).
#
#   ayana_generate_bindings()   (once, at the end of the top-level CMakeLists, after ayana_write_manifest())
#
# Runs tools/bindgen/ayana_bindgen.py whenever ayana-manifest.json changes and writes, under
# ${AYANA_BINDINGS_DIR}:
#   c/include/ayana/ayana_api.h, c/AyanaApi.g.cpp   the C ABI (compiled into ayana_scripting)
#   lua/LuaApi.g.cpp                                 the Lua bindings (compiled into ayana_scripting)
#   luau/ayana.d.luau                                Luau type definitions
#   csharp/Ayana.Engine.g.cs                         C# wrappers (M3 step 8 compiles them into Ayana.Engine)
#   cpp/include/ayana/module/Api.g.h                 C++ wrappers for gameplay modules (M3 step 11)

set(AYANA_BINDGEN_TOOL ${PROJECT_SOURCE_DIR}/tools/bindgen/ayana_bindgen.py CACHE INTERNAL "")
set(AYANA_BINDINGS_DIR ${CMAKE_BINARY_DIR}/generated/bindings CACHE INTERNAL "Generated script bindings")

function(ayana_generate_bindings)
    if(NOT TARGET ayana_manifest)
        return()
    endif()
    set(_d ${AYANA_BINDINGS_DIR})
    set(_outs
        ${_d}/c/include/ayana/ayana_api.h ${_d}/c/AyanaApi.g.cpp ${_d}/lua/LuaApi.g.cpp ${_d}/luau/ayana.d.luau
        ${_d}/csharp/Ayana.Engine.g.cs ${_d}/cpp/include/ayana/module/Api.g.h)
    add_custom_command(
        OUTPUT ${_outs}
        COMMAND Python3::Interpreter ${AYANA_BINDGEN_TOOL} --manifest ${AYANA_MANIFEST} --out-dir ${_d}
        # The generator skips unchanged files; touch keeps Ninja from rerunning it every build.
        COMMAND ${CMAKE_COMMAND} -E touch_nocreate ${_outs}
        DEPENDS ${AYANA_MANIFEST} ${AYANA_BINDGEN_TOOL}
        COMMENT "Script bindings (C ABI, Lua, Luau, C#, C++)"
        VERBATIM)
    add_custom_target(ayana_bindings ALL DEPENDS ${_outs})
    if(TARGET ayana_scripting)
        # File-level dependencies only: a target dependency would make the scripting module's reflection step
        # (an input of the manifest) wait for the bindings (made from the manifest).
        target_sources(ayana_scripting PRIVATE ${_d}/c/AyanaApi.g.cpp ${_d}/lua/LuaApi.g.cpp
                                               ${_d}/c/include/ayana/ayana_api.h)
        target_include_directories(ayana_scripting
            PUBLIC $<BUILD_INTERFACE:${_d}/c/include>
            PRIVATE ${PROJECT_SOURCE_DIR}/engine/scripting/src)
    endif()
    # The generated C# compiles (warnings as errors). M3 step 8 builds it into Ayana.Engine.
    if(AYANA_BUILD_TESTS AND AYANA_ENABLE_DOTNET)
        set(_proj ${CMAKE_BINARY_DIR}/csharp-bindings-check/BindingsCompile.csproj)
        configure_file(${PROJECT_SOURCE_DIR}/tests/csharp/BindingsCompile.csproj.in ${_proj} @ONLY)
        add_test(NAME csharp_bindings
            COMMAND ${AYANA_DOTNET_EXECUTABLE} build ${_proj} --nologo -v:q -o ${CMAKE_BINARY_DIR}/csharp-bindings-check/out
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
        set_tests_properties(csharp_bindings PROPERTIES TIMEOUT 300
            ENVIRONMENT "DOTNET_CLI_TELEMETRY_OPTOUT=1;DOTNET_NOLOGO=1;DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1")
    endif()
endfunction()
