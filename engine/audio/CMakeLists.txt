# miniaudio is compiled here as one C file (its own warnings off).
add_library(ayana_audio STATIC src/AudioEngine.cpp src/Placement.cpp src/Space.cpp ${miniaudio_SOURCE_DIR}/miniaudio.c)
add_library(ayana::audio ALIAS ayana_audio)
target_include_directories(ayana_audio PUBLIC include)
target_include_directories(ayana_audio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
target_link_libraries(ayana_audio PUBLIC ayana::core)
# Decoders: WAV, FLAC, MP3 (built in). No encoders. On Apple platforms the OS
# audio frameworks are linked directly; elsewhere miniaudio loads the audio
# libraries (ALSA, PulseAudio, WASAPI, ...) at runtime, so no dev packages are needed.
target_compile_definitions(ayana_audio PRIVATE MA_NO_ENCODING MA_NO_GENERATION)
set_source_files_properties(${miniaudio_SOURCE_DIR}/miniaudio.c PROPERTIES COMPILE_OPTIONS
                            "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
if(APPLE)
    target_compile_definitions(ayana_audio PRIVATE MA_NO_RUNTIME_LINKING)
    target_link_libraries(ayana_audio PRIVATE "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(ayana_audio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
ayana_set_warnings(ayana_audio)
