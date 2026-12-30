# What multiplayer's connection is built from (D-398), out of the sources that Dependencies.cmake fetched: OpenSSL's libcrypto (not on
# Windows), protobuf's small runtime, and GameNetworkingSockets. Their own builds would want more of each, and installed.

# --- libcrypto ---
if(NOT WIN32)
    find_program(AYANA_PERL perl REQUIRED)
    find_program(AYANA_MAKE NAMES make gmake REQUIRED)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_ossl_target $<IF:$<BOOL:${APPLE}>,darwin64-arm64-cc,linux-aarch64>)
    else()
        set(_ossl_target $<IF:$<BOOL:${APPLE}>,darwin64-x86_64-cc,linux-x86_64>)
    endif()
    set(_ossl ${CMAKE_BINARY_DIR}/openssl)
    set(_ossl_flags "-fPIC")
    if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
        set(_ossl_flags "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    endif()
    add_custom_command(
        OUTPUT ${_ossl}/libcrypto.a
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${openssl_SOURCE_DIR} -DOUT=${_ossl} -DCC=${CMAKE_C_COMPILER} -DFLAGS=${_ossl_flags}
                -DTARGET=${_ossl_target} -DPERL=${AYANA_PERL} -DMAKE=${AYANA_MAKE} -DLOG=${CMAKE_BINARY_DIR}/openssl.log
                -P ${CMAKE_CURRENT_LIST_DIR}/BuildOpenSSL.cmake
        DEPENDS ${CMAKE_CURRENT_LIST_DIR}/BuildOpenSSL.cmake
        COMMENT "Building OpenSSL's libcrypto"
        VERBATIM)
    add_custom_target(ayana_libcrypto_build DEPENDS ${_ossl}/libcrypto.a)
    add_library(ayana_libcrypto INTERFACE)
    add_dependencies(ayana_libcrypto ayana_libcrypto_build)
    target_include_directories(ayana_libcrypto SYSTEM INTERFACE ${_ossl}/include ${openssl_SOURCE_DIR}/include)
    target_link_libraries(ayana_libcrypto INTERFACE ${_ossl}/libcrypto.a)
endif()

# --- protobuf's small runtime ---
block()
    set(protobuf_SOURCE_DIR ${protobuf_SOURCE_DIR})
    include(${protobuf_SOURCE_DIR}/src/file_lists.cmake)
    add_library(ayana_protobuf_lite STATIC ${libprotobuf_lite_srcs} ${protobuf_SOURCE_DIR}/third_party/utf8_range/utf8_range.c)
endblock()
target_include_directories(ayana_protobuf_lite SYSTEM PUBLIC ${protobuf_SOURCE_DIR}/src ${protobuf_SOURCE_DIR}/third_party/utf8_range)
target_link_libraries(ayana_protobuf_lite PUBLIC absl::absl_check absl::absl_log absl::algorithm_container absl::any_invocable absl::base
    absl::bits absl::btree absl::cleanup absl::cord absl::core_headers absl::die_if_null absl::dynamic_annotations absl::flat_hash_map
    absl::flat_hash_set absl::function_ref absl::hash absl::int128 absl::layout absl::log absl::node_hash_map absl::random_random
    absl::raw_logging_internal absl::span absl::status absl::statusor absl::strings absl::synchronization absl::time)
ayana_disable_warnings(ayana_protobuf_lite)

# --- GameNetworkingSockets ---
set(_gns ${gamenetworkingsockets_SOURCE_DIR}/src)
set(_gns_out ${CMAKE_BINARY_DIR}/gns)
file(MAKE_DIRECTORY ${_gns_out})
set(_gns_messages)
foreach(_proto steamnetworkingsockets_messages steamnetworkingsockets_messages_certs steamnetworkingsockets_messages_udp)
    add_custom_command(
        OUTPUT ${_gns_out}/${_proto}.pb.cc ${_gns_out}/${_proto}.pb.h
        COMMAND ${protoc_bin_SOURCE_DIR}/bin/protoc${CMAKE_HOST_EXECUTABLE_SUFFIX} --cpp_out=lite:${_gns_out} -I ${_gns}/common ${_gns}/common/${_proto}.proto
        DEPENDS ${_gns}/common/${_proto}.proto
        VERBATIM)
    list(APPEND _gns_messages ${_gns_out}/${_proto}.pb.cc ${_gns_out}/${_proto}.pb.h)
endforeach()
file(GLOB _gns_client CONFIGURE_DEPENDS ${_gns}/steamnetworkingsockets/clientlib/*.cpp ${_gns}/steamnetworkingsockets/*.cpp)
add_library(ayana_gns STATIC ${_gns_messages} ${_gns_client}
    ${_gns}/common/steamid.cpp ${_gns}/common/crypto.cpp ${_gns}/common/crypto_textencode.cpp ${_gns}/common/keypair.cpp
    ${_gns}/tier0/dbg.cpp ${_gns}/tier0/platformtime.cpp ${_gns}/tier0/valve_tracelogging.cpp
    ${_gns}/tier1/netadr.cpp ${_gns}/tier1/utlbuffer.cpp ${_gns}/tier1/utlmemory.cpp ${_gns}/tier1/ipv6text.c ${_gns}/vstdlib/strtools.cpp)
# Without STEAMNETWORKINGSOCKETS_ENABLE_ICE: finding a way through routers needs a service to meet at, which there isn't.
target_compile_definitions(ayana_gns PUBLIC STEAMNETWORKINGSOCKETS_STATIC_LINK
    PRIVATE STEAMNETWORKINGSOCKETS_FOREXPORT GOOGLE_PROTOBUF_NO_RTTI VALVE_CRYPTO_ENABLE_25519 ENABLE_OPENSSLCONNECTION)
target_include_directories(ayana_gns SYSTEM PUBLIC ${gamenetworkingsockets_SOURCE_DIR}/include PRIVATE ${_gns_out} ${_gns} ${_gns}/common ${_gns}/public)
find_package(Threads REQUIRED)
target_link_libraries(ayana_gns PRIVATE ayana_protobuf_lite Threads::Threads)
if(WIN32)
    target_sources(ayana_gns PRIVATE ${_gns}/common/crypto_bcrypt.cpp ${_gns}/common/crypto_25519_donna.cpp
        ${_gns}/external/curve25519-donna/curve25519.c ${_gns}/external/curve25519-donna/curve25519_VALVE_sse2.c
        ${_gns}/external/ed25519-donna/ed25519_VALVE.c ${_gns}/external/ed25519-donna/ed25519_VALVE_sse2.c)
    target_compile_definitions(ayana_gns PUBLIC _WINDOWS
        PRIVATE VALVE_CRYPTO_BCRYPT VALVE_CRYPTO_25519_DONNA ED25519_HASH_BCRYPT _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
    target_link_libraries(ayana_gns PRIVATE ws2_32 crypt32 winmm iphlpapi bcrypt)
else()
    target_sources(ayana_gns PRIVATE ${_gns}/common/crypto_openssl.cpp ${_gns}/common/crypto_25519_openssl.cpp
        ${_gns}/common/crypto_digest_opensslevp.cpp ${_gns}/common/crypto_symmetric_opensslevp.cpp ${_gns}/common/opensslwrapper.cpp)
    target_compile_definitions(ayana_gns PUBLIC $<IF:$<BOOL:${APPLE}>,OSX,LINUX> PRIVATE VALVE_CRYPTO_OPENSSL VALVE_CRYPTO_25519_OPENSSLEVP)
    target_compile_options(ayana_gns PRIVATE -fno-strict-aliasing)
    if(AYANA_SANITIZE) # it writes numbers at odd addresses, which the processors here can; and calls its callbacks as taking a void*
        target_compile_options(ayana_gns PRIVATE -fno-sanitize=alignment $<$<CXX_COMPILER_ID:Clang>:-fno-sanitize=function>)
    endif()
    target_link_libraries(ayana_gns PRIVATE ayana_libcrypto)
    if(APPLE)
        target_link_libraries(ayana_gns PRIVATE "-framework CoreFoundation")
    endif()
endif()
ayana_disable_warnings(ayana_gns)
