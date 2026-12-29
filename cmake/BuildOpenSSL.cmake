# Builds libcrypto.a, and nothing else of OpenSSL (D-398): cmake -DSOURCE= -DOUT= -DCC= -DFLAGS= -DTARGET= -DLOG= -P BuildOpenSSL.cmake
# What GameNetworkingSockets uses is AES-GCM, SHA-256, HMAC, X25519, Ed25519 and random numbers; the rest is left out.
set(_without shared apps tests docs module dso engine legacy autoload-config ui-console
    ssl tls dtls quic http ocsp cms ts ct cmp comp srp psk sock
    des rc2 rc4 idea bf cast camellia aria seed sm2 sm3 sm4 whirlpool rmd160 md4 mdc2 siphash scrypt argon2
    ml-kem ml-dsa slh-dsa lms dh dsa ec2m)
list(TRANSFORM _without PREPEND "no-")
include(ProcessorCount)
ProcessorCount(_jobs)
if(_jobs EQUAL 0)
    set(_jobs 2)
endif()
file(MAKE_DIRECTORY ${OUT})
separate_arguments(_flags UNIX_COMMAND "${FLAGS}")
function(_run)
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY ${OUT} RESULT_VARIABLE _result OUTPUT_VARIABLE _output ERROR_VARIABLE _output)
    file(APPEND ${LOG} "${_output}")
    if(NOT _result EQUAL 0)
        string(LENGTH "${_output}" _length)
        if(_length GREATER 3000)
            math(EXPR _from "${_length} - 3000")
            string(SUBSTRING "${_output}" ${_from} -1 _output)
        endif()
        message(FATAL_ERROR "OpenSSL's libcrypto didn't build (${LOG}):\n${_output}")
    endif()
endfunction()
file(WRITE ${LOG} "")
_run(${CMAKE_COMMAND} -E env CC=${CC} ${PERL} ${SOURCE}/Configure ${TARGET} ${_without} -O2 ${_flags})
# Ninja's own job server isn't make's, and make warns of that.
_run(${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MFLAGS ${MAKE} -j${_jobs} build_generated)
_run(${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MFLAGS ${MAKE} -j${_jobs} libcrypto.a)
