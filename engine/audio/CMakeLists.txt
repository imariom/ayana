# miniaudio is compiled here as one C file (its own warnings off).
add_library(ayana_audio STATIC src/AudioEngine.cpp ${miniaudio_SOURCE_DIR}/miniaudio.c)
add_library(ayana::audio ALIAS ayana_audio)
target_include_directories(ayana_audio PUBLIC include)
target_include_directories(ayana_audio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
target_link_libraries(ayana_audio PUBLIC ayana::core)
# Decoders: WAV, FLAC, MP3 (built in). No encoders; link the OS audio frameworks
# directly instead of loading them at runtime.
target_compile_definitions(ayana_audio PRIVATE MA_NO_ENCODING MA_NO_GENERATION MA_NO_RUNTIME_LINKING)
set_source_files_properties(${miniaudio_SOURCE_DIR}/miniaudio.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
    target_link_libraries(ayana_audio PRIVATE "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(ayana_audio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
ayana_set_warnings(ayana_audio)
