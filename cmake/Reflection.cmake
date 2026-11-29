# Reflection codegen (D-032) and the reflection manifest (D-053).
#
#   ayana_reflect(<target> NAME <module> HEADERS <header>... [NO_MANIFEST])
#
# Runs tools/reflect/ayana_reflect.py over the headers at build time (again
# whenever one of them or the generator changes) and compiles the generated
# register_<module>() into <target>. Include <ayana/generated/reflect_<module>.h>
# and call ayana::reflect::generated::register_<module>(registry) once at startup.
#
# Each module also writes its part of the manifest (reflect_<module>.json);
# ayana_write_manifest() (called once, at the end of the top-level CMakeLists)
# merges them into ${CMAKE_BINARY_DIR}/ayana-manifest.json. NO_MANIFEST keeps a
# module out of it (test types).

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(AYANA_REFLECT_TOOL ${PROJECT_SOURCE_DIR}/tools/reflect/ayana_reflect.py CACHE INTERNAL "")
set(AYANA_MANIFEST_TOOL ${PROJECT_SOURCE_DIR}/tools/reflect/ayana_manifest.py CACHE INTERNAL "")
set(AYANA_MANIFEST ${CMAKE_BINARY_DIR}/ayana-manifest.json CACHE INTERNAL "The merged reflection manifest")

function(ayana_reflect target)
    cmake_parse_arguments(ARG "NO_MANIFEST" "NAME" "HEADERS" ${ARGN})
    if(NOT ARG_NAME OR NOT ARG_HEADERS)
        message(FATAL_ERROR "ayana_reflect(${target}): NAME and HEADERS are required")
    endif()
    set(_dir ${CMAKE_CURRENT_BINARY_DIR}/generated/reflect)
    set(_cpp ${_dir}/reflect_${ARG_NAME}.cpp)
    set(_hdr ${_dir}/include/ayana/generated/reflect_${ARG_NAME}.h)
    set(_json ${_dir}/reflect_${ARG_NAME}.json)
    set(_abs "")
    foreach(_h IN LISTS ARG_HEADERS)
        get_filename_component(_a ${_h} ABSOLUTE)
        list(APPEND _abs ${_a})
    endforeach()
    add_custom_command(
        OUTPUT ${_cpp} ${_hdr} ${_json}
        COMMAND Python3::Interpreter ${AYANA_REFLECT_TOOL} --name ${ARG_NAME}
                --out-cpp ${_cpp} --out-header ${_hdr} --out-json ${_json} ${_abs}
        DEPENDS ${_abs} ${AYANA_REFLECT_TOOL}
        COMMENT "Reflection: ${ARG_NAME}"
        VERBATIM)
    target_sources(${target} PRIVATE ${_cpp} ${_hdr})
    target_include_directories(${target} PUBLIC $<BUILD_INTERFACE:${_dir}/include>)
    if(NOT ARG_NO_MANIFEST)
        set_property(GLOBAL APPEND PROPERTY AYANA_MANIFEST_PARTS ${_json})
        set_property(GLOBAL APPEND PROPERTY AYANA_MANIFEST_TARGETS ${target})
    endif()
endfunction()

# Merges every module's manifest part into ${AYANA_MANIFEST} (built with the default target). Strict: a reflected
# field or API parameter whose type the bindings can't represent fails the build.
function(ayana_write_manifest)
    get_property(_parts GLOBAL PROPERTY AYANA_MANIFEST_PARTS)
    get_property(_targets GLOBAL PROPERTY AYANA_MANIFEST_TARGETS)
    if(NOT _parts)
        return()
    endif()
    add_custom_command(
        OUTPUT ${AYANA_MANIFEST}
        COMMAND Python3::Interpreter ${AYANA_MANIFEST_TOOL} --strict --root ${PROJECT_SOURCE_DIR}
                --out ${AYANA_MANIFEST} ${_parts}
        DEPENDS ${_parts} ${AYANA_MANIFEST_TOOL}
        COMMENT "Reflection manifest: ayana-manifest.json"
        VERBATIM)
    add_custom_target(ayana_manifest ALL DEPENDS ${AYANA_MANIFEST})
    add_dependencies(ayana_manifest ${_targets})
endfunction()
