# Compiler warning configuration for Ayana's own targets.
# Third-party code is included as SYSTEM and does not get these flags.

function(ayana_set_warnings target)
    if(MSVC)
        # /wd4324: "structure was padded due to alignment specifier" is what alignas() is for.
        set(_flags /W4 /permissive- /utf-8 /Zc:preprocessor /wd4324)
        if(AYANA_WARNINGS_AS_ERRORS)
            list(APPEND _flags /WX)
        endif()
        # The CRT's "unsafe function" deprecations (getenv, fopen, ...) and windows.h's min/max macros.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    else()
        set(_flags
            -Wall -Wextra -Wpedantic
            -Wshadow
            -Wnon-virtual-dtor
            -Wcast-align
            -Wconversion
            -Wsign-conversion
            -Wnull-dereference
            -Wformat=2
            -Wimplicit-fallthrough
            # Designated initializers that leave fields at their defaults ({.texture = t}) are
            # the house style; clang < 19 and GCC still warn about them, newer clang doesn't.
            -Wno-missing-field-initializers)
        # Old-style casts are only meaningful for C++ (not Objective-C++ bridging code).
        list(APPEND _flags $<$<COMPILE_LANGUAGE:CXX>:-Wold-style-cast>)
        if(AYANA_WARNINGS_AS_ERRORS)
            list(APPEND _flags -Werror)
        endif()
    endif()
    target_compile_options(${target} PRIVATE ${_flags})
endfunction()

# Silence all warnings for vendored third-party targets we compile ourselves.
function(ayana_disable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W0)
    else()
        target_compile_options(${target} PRIVATE -w)
    endif()
endfunction()

# Apple's ld (Xcode 15+) warns when the same static library appears twice on
# the link line, which CMake does deliberately to resolve transitive
# dependencies. The warning is harmless; silence it so builds stay clean.
if(APPLE)
    add_link_options(LINKER:-no_warn_duplicate_libraries)
endif()
