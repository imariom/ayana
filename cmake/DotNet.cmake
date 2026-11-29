# .NET detection (M3, D-049).
#
# Finds the dotnet host and the SDK's native hosting pack (nethost / hostfxr headers and libraries) for the
# host's runtime identifier. C# support is on when both are found; without them the build stays green and
# C# scripting is simply not built. The SDK version is pinned in global.json.
#
# Outputs:
#   AYANA_ENABLE_DOTNET       option (default: found)
#   AYANA_DOTNET_EXECUTABLE   the dotnet host
#   AYANA_DOTNET_RID          e.g. osx-arm64, linux-x64, win-x64
#   AYANA_NETHOST_DIR         folder with nethost.h, hostfxr.h, coreclr_delegates.h and the nethost library

set(_ayana_dotnet_hints)
if(DEFINED ENV{DOTNET_ROOT})
    list(APPEND _ayana_dotnet_hints "$ENV{DOTNET_ROOT}")
endif()
if(WIN32)
    list(APPEND _ayana_dotnet_hints "$ENV{USERPROFILE}/.dotnet" "$ENV{ProgramFiles}/dotnet")
else()
    list(APPEND _ayana_dotnet_hints "$ENV{HOME}/.dotnet" /usr/local/share/dotnet /usr/share/dotnet /usr/lib/dotnet)
endif()
find_program(AYANA_DOTNET_EXECUTABLE dotnet HINTS ${_ayana_dotnet_hints} DOC "The dotnet host")

# Runtime identifier of the host.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _ayana_cpu)
if(_ayana_cpu MATCHES "arm64|aarch64")
    set(_ayana_rid_arch arm64)
else()
    set(_ayana_rid_arch x64)
endif()
if(APPLE)
    set(AYANA_DOTNET_RID "osx-${_ayana_rid_arch}")
elseif(WIN32)
    set(AYANA_DOTNET_RID "win-${_ayana_rid_arch}")
else()
    set(AYANA_DOTNET_RID "linux-${_ayana_rid_arch}")
endif()

set(_ayana_dotnet_found OFF)
if(AYANA_DOTNET_EXECUTABLE)
    # The host pack lives next to the dotnet executable: packs/Microsoft.NETCore.App.Host.<rid>/<version>/.
    get_filename_component(_ayana_dotnet_real "${AYANA_DOTNET_EXECUTABLE}" REALPATH)
    get_filename_component(_ayana_dotnet_root "${_ayana_dotnet_real}" DIRECTORY)
    file(GLOB _ayana_host_packs LIST_DIRECTORIES true
         "${_ayana_dotnet_root}/packs/Microsoft.NETCore.App.Host.${AYANA_DOTNET_RID}/*")
    if(_ayana_host_packs)
        list(SORT _ayana_host_packs COMPARE NATURAL ORDER DESCENDING)
        list(GET _ayana_host_packs 0 _ayana_host_pack)
        set(_ayana_nethost "${_ayana_host_pack}/runtimes/${AYANA_DOTNET_RID}/native")
        if(EXISTS "${_ayana_nethost}/nethost.h" AND EXISTS "${_ayana_nethost}/hostfxr.h")
            set(AYANA_NETHOST_DIR "${_ayana_nethost}" CACHE PATH "Native hosting headers and nethost library" FORCE)
            set(_ayana_dotnet_found ON)
        endif()
    endif()
endif()

option(AYANA_ENABLE_DOTNET "Build C# scripting (needs the .NET SDK pinned in global.json)" ${_ayana_dotnet_found})

if(AYANA_ENABLE_DOTNET)
    if(NOT _ayana_dotnet_found)
        message(FATAL_ERROR "AYANA_ENABLE_DOTNET is ON but no .NET SDK with the ${AYANA_DOTNET_RID} host pack was "
                            "found. Install the SDK version in global.json, or set DOTNET_ROOT.")
    endif()
    execute_process(COMMAND "${AYANA_DOTNET_EXECUTABLE}" --version
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
                    OUTPUT_VARIABLE _ayana_dotnet_version OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE _ayana_dotnet_result ERROR_QUIET)
    if(NOT _ayana_dotnet_result EQUAL 0)
        message(FATAL_ERROR "dotnet --version failed in ${PROJECT_SOURCE_DIR}: is the SDK in global.json installed?")
    endif()
    message(STATUS "Ayana: C# scripting ON (.NET SDK ${_ayana_dotnet_version}, ${AYANA_DOTNET_RID}, nethost in ${AYANA_NETHOST_DIR})")
else()
    message(STATUS "Ayana: C# scripting OFF (no .NET SDK found, or AYANA_ENABLE_DOTNET=OFF)")
endif()
