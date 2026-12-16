# The installed copy (D-203): `cmake --install <build> --component ayana --prefix <folder>` makes a folder that runs
# on its own, wherever it's moved to:
#   bin/          ayana-editor, ayana-player, ayana-mcp, ayana-build, and managed/ (the .NET assemblies)
#   share/ayana/  samples/, docs/, README.md, the templates' images, the C++ module SDK and the reflection manifest,
#                 laid out as in the source tree, so core/Paths.h can swap one root for the other.

function(ayana_install)
    set(_data share/ayana)
    foreach(_exe ayana-editor ayana-player ayana-mcp ayana-build)
        if(TARGET ${_exe})
            install(TARGETS ${_exe} RUNTIME DESTINATION bin COMPONENT ayana)
        endif()
    endforeach()
    if(TARGET ayana_dotnet)
        install(DIRECTORY ${AYANA_MANAGED_DIR} DESTINATION bin COMPONENT ayana PATTERN "*.pdb" EXCLUDE)
    endif()
    # Not the per-machine Library/ caches, nor hidden files.
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/samples DESTINATION ${_data} COMPONENT ayana
        PATTERN "Library" EXCLUDE PATTERN ".*" EXCLUDE)
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/docs DESTINATION ${_data} COMPONENT ayana PATTERN ".*" EXCLUDE)
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/editor/assets/templates DESTINATION ${_data}/editor/assets COMPONENT ayana)
    install(FILES ${PROJECT_SOURCE_DIR}/README.md ${PROJECT_SOURCE_DIR}/LICENSE ${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md
        DESTINATION ${_data} COMPONENT ayana)
    if(TARGET ayana_module_sdk)
        install(DIRECTORY ${AYANA_MODULE_SDK} DESTINATION ${_data} COMPONENT ayana)
    endif()
    if(TARGET ayana_manifest)
        install(FILES ${AYANA_MANIFEST} DESTINATION ${_data} COMPONENT ayana)
    endif()
endfunction()
