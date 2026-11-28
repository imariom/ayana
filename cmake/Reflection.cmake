# Reflection codegen (D-032).
#
#   ayana_reflect(<target> NAME <module> HEADERS <header>...)
#
# Runs tools/reflect/ayana_reflect.py over the headers at build time (again
# whenever one of them or the generator changes) and compiles the generated
# register_<module>() into <target>. Include <ayana/generated/reflect_<module>.h>
# and call ayana::reflect::generated::register_<module>(registry) once at startup.

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(AYANA_REFLECT_TOOL ${PROJECT_SOURCE_DIR}/tools/reflect/ayana_reflect.py CACHE INTERNAL "")

function(ayana_reflect target)
    cmake_parse_arguments(ARG "" "NAME" "HEADERS" ${ARGN})
    if(NOT ARG_NAME OR NOT ARG_HEADERS)
        message(FATAL_ERROR "ayana_reflect(${target}): NAME and HEADERS are required")
    endif()
    set(_dir ${CMAKE_CURRENT_BINARY_DIR}/generated/reflect)
    set(_cpp ${_dir}/reflect_${ARG_NAME}.cpp)
    set(_hdr ${_dir}/include/ayana/generated/reflect_${ARG_NAME}.h)
    set(_abs "")
    foreach(_h IN LISTS ARG_HEADERS)
        get_filename_component(_a ${_h} ABSOLUTE)
        list(APPEND _abs ${_a})
    endforeach()
    add_custom_command(
        OUTPUT ${_cpp} ${_hdr}
        COMMAND Python3::Interpreter ${AYANA_REFLECT_TOOL} --name ${ARG_NAME}
                --out-cpp ${_cpp} --out-header ${_hdr} ${_abs}
        DEPENDS ${_abs} ${AYANA_REFLECT_TOOL}
        COMMENT "Reflection: ${ARG_NAME}"
        VERBATIM)
    target_sources(${target} PRIVATE ${_cpp} ${_hdr})
    target_include_directories(${target} PUBLIC $<BUILD_INTERFACE:${_dir}/include>)
endfunction()
