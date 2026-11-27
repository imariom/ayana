# ayana_add_shaders(<target> SOURCES <file.slang>... [INCLUDE_DIRS <dir>...])
#
# Compiles each Slang module at build time and embeds the result in a
# generated header, so shaders ship inside the binary:
#
#   #include <ayana/shaders/<name>.h>
#   ayana::shaders::<name>::metal   // MSL source bytes (std::span via ::metalCode())
#
# Every [shader("...")]-attributed entry point in the module is compiled.
# Targets: Metal source today. SPIR-V / DXIL / WGSL are added here later by
# emitting more arrays into the same header.

set(AYANA_SHADER_EMBED_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/EmbedFile.cmake)

function(ayana_add_shaders target)
    cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDE_DIRS" ${ARGN})
    if(NOT AYANA_SLANGC)
        message(FATAL_ERROR "ayana_add_shaders: slangc was not found")
    endif()

    set(_outdir ${CMAKE_CURRENT_BINARY_DIR}/generated/shaders)
    set(_includes "")
    foreach(_dir IN LISTS ARG_INCLUDE_DIRS)
        get_filename_component(_absdir ${_dir} ABSOLUTE)
        list(APPEND _includes -I ${_absdir})
    endforeach()

    set(_headers "")
    foreach(_src IN LISTS ARG_SOURCES)
        get_filename_component(_abs ${_src} ABSOLUTE)
        get_filename_component(_name ${_src} NAME_WE)
        string(MAKE_C_IDENTIFIER ${_name} _ident)
        set(_msl ${_outdir}/${_name}.metal)
        set(_hdr ${_outdir}/ayana/shaders/${_name}.h)

        add_custom_command(
            OUTPUT ${_msl}
            COMMAND ${AYANA_SLANGC} ${_abs} -target metal ${_includes}
                    -o ${_msl} -depfile ${_msl}.d
            DEPENDS ${_abs} ${AYANA_SLANGC}
            DEPFILE ${_msl}.d
            COMMENT "Slang: ${_name}.slang -> Metal"
            VERBATIM)

        add_custom_command(
            OUTPUT ${_hdr}
            COMMAND ${CMAKE_COMMAND} -DINPUT=${_msl} -DOUTPUT=${_hdr}
                    -DNAMESPACE=ayana::shaders::${_ident} -DNAME=metal
                    -P ${AYANA_SHADER_EMBED_SCRIPT}
            DEPENDS ${_msl} ${AYANA_SHADER_EMBED_SCRIPT}
            COMMENT "Embedding shader ${_name}"
            VERBATIM)
        list(APPEND _headers ${_hdr})
    endforeach()

    target_sources(${target} PRIVATE ${_headers})
    target_include_directories(${target} PUBLIC ${_outdir})
endfunction()

# ayana_embed_files(<target> NAMESPACE <ns> FILES <file>...)
# Embeds arbitrary files (fonts, icons) as constexpr byte arrays. For a file
# "Inter-Regular.ttf" the header is <ayana/embedded/Inter-Regular.h> and the
# array is <ns>::Inter_Regular.
function(ayana_embed_files target)
    cmake_parse_arguments(ARG "" "NAMESPACE" "FILES" ${ARGN})
    set(_outdir ${CMAKE_CURRENT_BINARY_DIR}/generated/embedded)
    set(_headers "")
    foreach(_file IN LISTS ARG_FILES)
        get_filename_component(_abs ${_file} ABSOLUTE)
        get_filename_component(_name ${_file} NAME_WE)
        string(MAKE_C_IDENTIFIER ${_name} _ident)
        set(_hdr ${_outdir}/ayana/embedded/${_name}.h)
        add_custom_command(
            OUTPUT ${_hdr}
            COMMAND ${CMAKE_COMMAND} -DINPUT=${_abs} -DOUTPUT=${_hdr}
                    -DNAMESPACE=${ARG_NAMESPACE} -DNAME=${_ident}
                    -P ${AYANA_SHADER_EMBED_SCRIPT}
            DEPENDS ${_abs} ${AYANA_SHADER_EMBED_SCRIPT}
            COMMENT "Embedding ${_name}"
            VERBATIM)
        list(APPEND _headers ${_hdr})
    endforeach()
    target_sources(${target} PRIVATE ${_headers})
    target_include_directories(${target} PRIVATE ${_outdir})
endfunction()
