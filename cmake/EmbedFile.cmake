# Script mode:
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAMESPACE=<ns> -DNAME=<identifier> -P EmbedFile.cmake
# Writes a header with the file's bytes as a constexpr array `<NAMESPACE>::<NAME>`
# and an accessor `<NAMESPACE>::<NAME>Code()` returning a std::span.
if(HEX_TEXT) # it's written in hexadecimal already (PackDxil.cmake)
    file(READ ${INPUT} _hex)
else()
    file(READ ${INPUT} _hex HEX)
endif()
string(LENGTH "${_hex}" _len)
math(EXPR _size "${_len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
# With -DMODULE=<name> (shaders), the accessor asks ayana::shaders::code() first, so a development editor can replace the
# code live (TODO 4.4, D-277).
if(DEFINED MODULE)
    set(_include "#include <ayana/core/ShaderCode.h>\n")
    set(_body "return ayana::shaders::code(\"${MODULE}\", \"${NAME}\", {${NAME}, sizeof(${NAME})});")
else()
    set(_include "")
    set(_body "return {${NAME}, sizeof(${NAME})};")
endif()
file(WRITE ${OUTPUT}
"// Generated from ${INPUT}. Do not edit.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
${_include}
namespace ${NAMESPACE} {
inline constexpr std::uint8_t ${NAME}[${_size}] = {${_bytes}};
inline std::span<const std::uint8_t> ${NAME}Code() { ${_body} }
} // namespace ${NAMESPACE}
")
