# ayana_add_shaders(<target> SOURCES <file.slang>... [RAYS <file.slang>...] [INCLUDE_DIRS <dir>...] [NO_METAL])
#
# Compiles each Slang module at build time and embeds the result in a
# generated header, so shaders ship inside the binary:
#
#   #include <ayana/shaders/<name>.h>
#   ayana::shaders::<name>::metalCode()   // a Metal library, or MSL source without Apple's Metal Toolchain (D-371)
#   ayana::shaders::<name>::spirvCode()   // SPIR-V, all entry points, names kept (Vulkan)
#   ayana::shaders::<name>::dxilCode()    // on Windows: DXIL, a container for each entry point (Direct3D 12, D-381)
#   ayana::shaders::<name>::codes()       // all of them, for rhi::shaderDesc()
#
# Those after RAYS trace rays (D-385). They're only built for the API that can on this system, Metal on a Mac and Vulkan elsewhere,
# as they're large; the others' code is empty. NO_METAL leaves Metal's out, for a shader that only the other backends use.
# Every [shader("...")]-attributed entry point in the module is compiled.
# WGSL can be added here later the same way.

set(AYANA_SHADER_EMBED_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/EmbedFile.cmake)
set(AYANA_DXIL_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/PackDxil.cmake)
set(AYANA_METAL_LIBRARY_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/MetalLibrary.cmake)

# Metal shaders are compiled here when Apple's Metal Toolchain is installed (`xcodebuild -downloadComponent MetalToolchain`),
# so a game's first launch doesn't have to (D-371). Without it the source is embedded, and the system compiles it.
if(APPLE AND NOT DEFINED AYANA_METAL_LIBRARIES)
    file(WRITE ${CMAKE_BINARY_DIR}/metal_check.metal "kernel void check() {}\n")
    execute_process(COMMAND xcrun -sdk macosx metal -std=metal3.0 -c ${CMAKE_BINARY_DIR}/metal_check.metal -o ${CMAKE_BINARY_DIR}/metal_check.air
                    RESULT_VARIABLE _metal_result OUTPUT_QUIET ERROR_QUIET)
    if(_metal_result EQUAL 0)
        set(AYANA_METAL_LIBRARIES ON CACHE BOOL "Compile the Metal shaders at build time (needs Apple's Metal Toolchain)")
    else()
        message(STATUS "Ayana: no Metal Toolchain, so Metal shaders are compiled at a game's first launch, which takes longer "
                       "(xcodebuild -downloadComponent MetalToolchain)")
    endif()
endif()

function(ayana_add_shaders target)
    cmake_parse_arguments(ARG "NO_METAL" "" "SOURCES;RAYS;INCLUDE_DIRS" ${ARGN})
    if(NOT AYANA_SLANGC)
        message(FATAL_ERROR "ayana_add_shaders: slangc was not found")
    endif()

    set(_outdir ${CMAKE_CURRENT_BINARY_DIR}/generated/shaders)
    set(_includes "")
    set(_folders "")
    foreach(_dir IN LISTS ARG_INCLUDE_DIRS)
        get_filename_component(_absdir ${_dir} ABSOLUTE)
        list(APPEND _folders ${_absdir})
        list(APPEND _includes -I ${_absdir})
    endforeach()

    set(_headers "")
    foreach(_src IN LISTS ARG_SOURCES ARG_RAYS)
        set(_targets metal spirv)
        if(_src IN_LIST ARG_RAYS)
            if(APPLE)
                set(_targets metal)
            else()
                set(_targets spirv)
            endif()
        elseif(AYANA_RHI_D3D12)
            list(APPEND _targets dxil)
        endif()
        if(ARG_NO_METAL)
            list(REMOVE_ITEM _targets metal)
        endif()
        get_filename_component(_abs ${_src} ABSOLUTE)
        get_filename_component(_name ${_src} NAME_WE)
        string(MAKE_C_IDENTIFIER ${_name} _ident)
        set(_hdr ${_outdir}/ayana/shaders/${_name}.h)
        # One output per target (all entry points of the module, with their own names) embedded as <name>_<target>.h.
        set(_part_includes "")
        set(_codes "")
        foreach(_target metal spirv dxil)
            if(NOT _target IN_LIST _targets)
                string(APPEND _codes ".${_target} = {}, ")
                continue()
            endif()
            set(_hex OFF)
            if(_target STREQUAL "metal")
                set(_out ${_outdir}/${_name}.metal)
                set(_flags -target metal)
            elseif(_target STREQUAL "spirv")
                set(_out ${_outdir}/${_name}.spv)
                set(_flags -target spirv -fvk-use-entrypoint-name)
            else()
                set(_out ${_outdir}/${_name}.dxil)
                set(_hex ON)
            endif()
            set(_embed ${_out})
            if(_target STREQUAL "metal" AND AYANA_METAL_LIBRARIES)
                set(_embed ${_outdir}/${_name}.metallib)
                add_custom_command(
                    OUTPUT ${_embed}
                    COMMAND ${CMAKE_COMMAND} -DINPUT=${_out} -DOUTPUT=${_embed} -DTARGET=${CMAKE_OSX_DEPLOYMENT_TARGET} -P ${AYANA_METAL_LIBRARY_SCRIPT}
                    DEPENDS ${_out} ${AYANA_METAL_LIBRARY_SCRIPT}
                    COMMENT "Metal: ${_name}.metal -> library"
                    VERBATIM)
            endif()
            set(_part ${_outdir}/ayana/shaders/${_name}_${_target}.h)
            if(_target STREQUAL "dxil")
                add_custom_command(
                    OUTPUT ${_out}
                    COMMAND ${CMAKE_COMMAND} -DSLANGC=${AYANA_SLANGC} -DDXC=${AYANA_DXC} -DINPUT=${_abs} -DOUTPUT=${_out} "-DINCLUDES=${_folders}" -P ${AYANA_DXIL_SCRIPT}
                    DEPENDS ${_abs} ${AYANA_SLANGC} ${AYANA_DXC}/dxcompiler.dll ${AYANA_DXIL_SCRIPT}
                    DEPFILE ${_out}.d
                    COMMENT "Slang: ${_name}.slang -> dxil"
                    VERBATIM)
            else()
                add_custom_command(
                    OUTPUT ${_out}
                    COMMAND ${AYANA_SLANGC} ${_abs} ${_flags} ${_includes} -o ${_out} -depfile ${_out}.d
                    DEPENDS ${_abs} ${AYANA_SLANGC}
                    DEPFILE ${_out}.d
                    COMMENT "Slang: ${_name}.slang -> ${_target}"
                    VERBATIM)
            endif()
            add_custom_command(
                OUTPUT ${_part}
                COMMAND ${CMAKE_COMMAND} -DINPUT=${_embed} -DOUTPUT=${_part} -DHEX_TEXT=${_hex}
                        -DNAMESPACE=ayana::shaders::${_ident} -DNAME=${_target} -DMODULE=${_name}
                        -P ${AYANA_SHADER_EMBED_SCRIPT}
                DEPENDS ${_embed} ${AYANA_SHADER_EMBED_SCRIPT}
                COMMENT "Embedding shader ${_name} (${_target})"
                VERBATIM)
            list(APPEND _headers ${_part})
            string(APPEND _part_includes "#include <ayana/shaders/${_name}_${_target}.h>\n")
            string(APPEND _codes ".${_target} = ${_target}Code(), ")
        endforeach()
        file(GENERATE OUTPUT ${_hdr} CONTENT
"// Generated by ayana_add_shaders(). Do not edit.
#pragma once
${_part_includes}
namespace ayana::shaders::${_ident} {
inline ShaderCodes codes() { return {${_codes}}; }
} // namespace ayana::shaders::${_ident}
")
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
