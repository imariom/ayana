# The installed copy (D-203): `cmake --install <build> --component ayana --prefix <folder>` makes a folder that runs
# on its own, wherever it's moved to:
#   bin/          ayana-editor, ayana-player, ayana-mcp, ayana-build, and managed/ (the .NET assemblies)
#   share/ayana/  samples/, docs/, README.md, the templates' images, the C++ module SDK and the reflection manifest,
#                 laid out as in the source tree, so core/Paths.h can swap one root for the other.
#
# On macOS `--component ayana-app` makes <folder>/Ayana.app instead (D-234): the same files, with the programs in
# Contents/MacOS and everything else, managed/ included, in Contents/Resources/ayana.

# The files of one layout: programs in `bin`, the .NET assemblies in `managed`, the rest in `data`.
function(_ayana_install_files component bin managed data)
    foreach(_exe ayana-editor ayana-player ayana-mcp ayana-build)
        if(TARGET ${_exe})
            install(TARGETS ${_exe} RUNTIME DESTINATION ${bin} COMPONENT ${component} ${ARGN})
        endif()
    endforeach()
    if(TARGET ayana_dotnet)
        install(DIRECTORY ${AYANA_MANAGED_DIR}/ DESTINATION ${managed} COMPONENT ${component} ${ARGN} PATTERN "*.pdb" EXCLUDE)
    endif()
    # Not the per-machine Library/ caches, nor hidden files.
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/samples DESTINATION ${data} COMPONENT ${component} ${ARGN}
        PATTERN "Library" EXCLUDE PATTERN ".*" EXCLUDE)
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/docs DESTINATION ${data} COMPONENT ${component} ${ARGN} PATTERN ".*" EXCLUDE)
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/editor/assets/templates DESTINATION ${data}/editor/assets
        COMPONENT ${component} ${ARGN})
    install(FILES ${PROJECT_SOURCE_DIR}/README.md ${PROJECT_SOURCE_DIR}/FEATURES.md ${PROJECT_SOURCE_DIR}/LICENSE ${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md
        DESTINATION ${data} COMPONENT ${component} ${ARGN})
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/licenses DESTINATION ${data} COMPONENT ${component} ${ARGN})
    install(FILES ${PROJECT_SOURCE_DIR}/editor/assets/branding/logo-full.svg # the README shows them
        ${PROJECT_SOURCE_DIR}/editor/assets/branding/logo-full-light.svg
        DESTINATION ${data}/editor/assets/branding COMPONENT ${component} ${ARGN})
    # slangc and the engine's shaders, which a project's own are compiled with (D-354): about 40 MB. Not its optional LLVM part.
    if(AYANA_SLANGC)
        install(DIRECTORY ${PROJECT_SOURCE_DIR}/shaders DESTINATION ${data} COMPONENT ${component} ${ARGN})
        get_filename_component(_slang ${AYANA_SLANGC} DIRECTORY)
        get_filename_component(_slang ${_slang} DIRECTORY)
        install(PROGRAMS ${AYANA_SLANGC} DESTINATION ${data}/slang/bin COMPONENT ${component} ${ARGN})
        if(WIN32)
            file(GLOB _slang_libs ${_slang}/bin/slang*.dll)
            set(_slang_to bin)
        else()
            file(GLOB _slang_libs ${_slang}/lib/libslang*.dylib ${_slang}/lib/libslang*.so*)
            set(_slang_to lib)
        endif()
        list(FILTER _slang_libs EXCLUDE REGEX "llvm|glsl-module")
        foreach(_lib IN LISTS _slang_libs) # links stay links
            install(PROGRAMS ${_lib} DESTINATION ${data}/slang/${_slang_to} COMPONENT ${component} ${ARGN})
        endforeach()
        if(AYANA_DXC) # Direct3D's, beside it (D-387). Its licenses are in licenses/
            install(PROGRAMS ${AYANA_DXC}/dxcompiler.dll ${AYANA_DXC}/dxil.dll DESTINATION ${data}/slang/bin COMPONENT ${component} ${ARGN})
        endif()
        install(FILES ${_slang}/LICENSE DESTINATION ${data}/slang COMPONENT ${component} ${ARGN})
        install(DIRECTORY ${_slang}/LICENSES ${_slang}/third-party-notices DESTINATION ${data}/slang COMPONENT ${component} ${ARGN} OPTIONAL)
    endif()
    if(TARGET ayana_module_sdk)
        install(DIRECTORY ${AYANA_MODULE_SDK} DESTINATION ${data} COMPONENT ${component} ${ARGN})
    endif()
    if(TARGET ayana_manifest)
        install(FILES ${AYANA_MANIFEST} DESTINATION ${data} COMPONENT ${component} ${ARGN})
        install(FILES ${AYANA_BINDINGS_DIR}/luau/ayana.d.luau DESTINATION ${data} COMPONENT ${component} ${ARGN}) # the Code panel's help for Lua
    endif()
endfunction()

function(ayana_install)
    _ayana_install_files(ayana bin bin/managed share/ayana)
    if(NOT APPLE OR NOT TARGET ayana-editor)
        return()
    endif()
    # EXCLUDE_FROM_ALL: only when the component is asked for by name.
    set(_contents Ayana.app/Contents)
    _ayana_install_files(ayana-app ${_contents}/MacOS ${_contents}/Resources/ayana/managed ${_contents}/Resources/ayana
        EXCLUDE_FROM_ALL)
    set(AYANA_BUNDLE_NAME "Ayana")
    set(AYANA_BUNDLE_ID "dev.ayana.editor")
    set(AYANA_BUNDLE_FILES "
    <key>CFBundleExecutable</key>
    <string>ayana-editor</string>
    <key>CFBundleIconFile</key>
    <string>Ayana</string>
    <key>LSMinimumSystemVersion</key>
    <string>${CMAKE_OSX_DEPLOYMENT_TARGET}</string>
    <key>LSApplicationCategoryType</key>
    <string>public.app-category.developer-tools</string>")
    configure_file(${PROJECT_SOURCE_DIR}/editor/macos/Info.plist.in ${CMAKE_BINARY_DIR}/Ayana.app-Info.plist @ONLY)
    install(FILES ${CMAKE_BINARY_DIR}/Ayana.app-Info.plist DESTINATION ${_contents} RENAME Info.plist
        COMPONENT ayana-app EXCLUDE_FROM_ALL)
    install(FILES ${PROJECT_SOURCE_DIR}/editor/assets/branding/app-icon.icns DESTINATION ${_contents}/Resources
        RENAME Ayana.icns COMPONENT ayana-app EXCLUDE_FROM_ALL)
    # An ad-hoc signature, enough to run on this machine. The programs first: the app's signature covers theirs.
    install(CODE [[
        set(_app "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/Ayana.app")
        foreach(_part Contents/MacOS/ayana-player Contents/MacOS/ayana-mcp Contents/MacOS/ayana-build "")
            if(EXISTS "${_app}/${_part}")
                execute_process(COMMAND /usr/bin/codesign --force -s - "${_app}/${_part}"
                    RESULT_VARIABLE _failed ERROR_VARIABLE _said)
                if(_failed)
                    message(FATAL_ERROR "codesign failed for ${_app}/${_part}:\n${_said}")
                endif()
            endif()
        endforeach()
        message(STATUS "Made ${_app}")
    ]] COMPONENT ayana-app EXCLUDE_FROM_ALL)
endfunction()
