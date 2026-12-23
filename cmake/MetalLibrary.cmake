# Script mode: cmake -DINPUT=<file.metal> -DOUTPUT=<file.metallib> -DTARGET=<macOS version> -P MetalLibrary.cmake
# Compiles Metal source to a library (D-371). Slang gives every entry point all of its module's textures, and the linker
# warns when a vertex function has one that can be written, though it isn't: only that message is left out.
execute_process(COMMAND xcrun -sdk macosx metal -std=metal3.0 -mmacosx-version-min=${TARGET} -w ${INPUT} -o ${OUTPUT}
                RESULT_VARIABLE _result OUTPUT_VARIABLE _text ERROR_VARIABLE _text)
string(REGEX REPLACE "air-lld: warning: writable texture argument [^\n]* used in non-void vertex function [^\n]*\n?" "" _text "${_text}")
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "${_text}")
elseif(NOT _text STREQUAL "")
    message("${_text}")
endif()
