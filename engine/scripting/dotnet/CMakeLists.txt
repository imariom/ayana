# .NET hosting (D-056): the native host (ayana_dotnet) and the managed assemblies it loads (built with dotnet into
# ${AYANA_MANAGED_DIR}). Only when AYANA_ENABLE_DOTNET (cmake/DotNet.cmake).

set(AYANA_MANAGED_DIR ${CMAKE_BINARY_DIR}/bin/managed CACHE INTERNAL "Ayana's managed assemblies")
set(_src ${PROJECT_SOURCE_DIR}/managed)
file(GLOB_RECURSE _managed_sources CONFIGURE_DEPENDS ${_src}/*.cs ${_src}/*.csproj ${_src}/*.props)
set(_outs ${AYANA_MANAGED_DIR}/Ayana.Runtime.dll ${AYANA_MANAGED_DIR}/Ayana.Engine.dll
          ${AYANA_MANAGED_DIR}/Ayana.Runtime.runtimeconfig.json)
add_custom_command(
    OUTPUT ${_outs}
    COMMAND ${CMAKE_COMMAND} -E env DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1
            ${AYANA_DOTNET_EXECUTABLE} build ${_src}/Ayana.Runtime/Ayana.Runtime.csproj -c $<IF:$<CONFIG:Debug>,Debug,Release>
            --nologo -v:q -o ${AYANA_MANAGED_DIR}
            -p:AyanaObjDir=${CMAKE_BINARY_DIR}/managed-obj -p:AyanaBindingsDir=${AYANA_BINDINGS_DIR}
    COMMAND ${CMAKE_COMMAND} -E touch_nocreate ${_outs}
    DEPENDS ${_managed_sources} ${AYANA_BINDINGS_DIR}/csharp/Ayana.Engine.g.cs
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    COMMENT "Managed: Ayana.Runtime, Ayana.Engine (dotnet build)"
    VERBATIM)
# The help for C# in the editor's Code panel (TODO 8.2, D-420): editor-only, a game's build doesn't take it along.
set(_help ${PROJECT_SOURCE_DIR}/managed/Ayana.CodeHelp)
add_custom_command(
    OUTPUT ${AYANA_MANAGED_DIR}/Ayana.CodeHelp.dll
    COMMAND ${CMAKE_COMMAND} -E env DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1
            ${AYANA_DOTNET_EXECUTABLE} build ${_help}/Ayana.CodeHelp.csproj -c Release
            --nologo -v:q -o ${AYANA_MANAGED_DIR} -p:AyanaObjDir=${CMAKE_BINARY_DIR}/managed-obj
    COMMAND ${CMAKE_COMMAND} -E touch_nocreate ${AYANA_MANAGED_DIR}/Ayana.CodeHelp.dll
    DEPENDS ${_help}/Ayana.CodeHelp.csproj ${_help}/Program.cs ${_help}/Scripts.cs ${_src}/Directory.Build.props ${_outs}
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    COMMENT "Managed: Ayana.CodeHelp (dotnet build)"
    VERBATIM)
add_custom_target(ayana_managed ALL DEPENDS ${_outs} ${AYANA_MANAGED_DIR}/Ayana.CodeHelp.dll)

# nethost: the static library from the SDK's host pack (MIT).
if(WIN32)
    set(_nethost ${AYANA_NETHOST_DIR}/libnethost.lib)
else()
    set(_nethost ${AYANA_NETHOST_DIR}/libnethost.a)
endif()
add_library(ayana_dotnet STATIC src/DotNetHost.cpp src/CSharpScripts.cpp)
add_library(ayana::dotnet ALIAS ayana_dotnet)
target_include_directories(ayana_dotnet PUBLIC include SYSTEM PRIVATE ${AYANA_NETHOST_DIR})
target_include_directories(ayana_dotnet PUBLIC $<BUILD_INTERFACE:${AYANA_BINDINGS_DIR}/c/include>)
target_link_libraries(ayana_dotnet PUBLIC ayana::core ayana::scripting PRIVATE ${_nethost} ${CMAKE_DL_LIBS})
if(WIN32)
    target_compile_definitions(ayana_dotnet PRIVATE NETHOST_USE_AS_STATIC)
    target_link_libraries(ayana_dotnet PRIVATE advapi32) # nethost reads the install location from the registry
endif()
target_compile_definitions(ayana_dotnet PUBLIC AYANA_HAS_DOTNET=1 AYANA_MANAGED_DIR="${AYANA_MANAGED_DIR}")
# Where the build's .NET lives: the host falls back to it when DOTNET_ROOT and the global install have none.
get_filename_component(_dotnet_real ${AYANA_DOTNET_EXECUTABLE} REALPATH)
get_filename_component(_dotnet_root ${_dotnet_real} DIRECTORY)
target_compile_definitions(ayana_dotnet PRIVATE AYANA_DOTNET_ROOT="${_dotnet_root}"
                                                AYANA_DOTNET_EXECUTABLE="${AYANA_DOTNET_EXECUTABLE}"
                                                AYANA_DOTNET_RID="${AYANA_DOTNET_RID}")
ayana_set_warnings(ayana_dotnet)
add_dependencies(ayana_dotnet ayana_managed)
