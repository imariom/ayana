# Script mode:
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAMESPACE=<ns> -DNAME=<identifier> -P EmbedFile.cmake
# Writes a header with the file's bytes as a constexpr array `<NAMESPACE>::<NAME>`
# and an accessor `<NAMESPACE>::<NAME>Code()` returning a std::span.
file(READ ${INPUT} _hex HEX)
string(LENGTH "${_hex}" _len)
math(EXPR _size "${_len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
file(WRITE ${OUTPUT}
"// Generated from ${INPUT}. Do not edit.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace ${NAMESPACE} {
inline constexpr std::uint8_t ${NAME}[${_size}] = {${_bytes}};
inline std::span<const std::uint8_t> ${NAME}Code() { return {${NAME}, sizeof(${NAME})}; }
} // namespace ${NAMESPACE}
")
