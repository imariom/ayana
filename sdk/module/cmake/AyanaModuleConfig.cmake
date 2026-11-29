# Ayana's C++ gameplay module SDK (D-060), staged by the engine build in <build>/sdk. A project's Source/CMakeLists.txt:
#
#   cmake_minimum_required(VERSION 3.28)
#   project(Game CXX)
#   find_package(AyanaModule REQUIRED)   # the editor passes AyanaModule_DIR
#   ayana_add_module(Game)                # every .cpp under Source/ (or SOURCES ...)
#
# The editor configures it with AYANA_MODULE_OUTPUT_DIR = <project>/Library/Modules.

get_filename_component(AYANA_MODULE_SDK "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(ayana_add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    if(NOT ARG_SOURCES)
        file(GLOB_RECURSE ARG_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
    endif()
    add_library(${name} SHARED ${ARG_SOURCES} ${AYANA_MODULE_SDK}/src/ModuleMain.cpp)
    target_include_directories(${name} PRIVATE ${AYANA_MODULE_SDK}/include)
    target_compile_features(${name} PRIVATE cxx_std_20)
    set_target_properties(${name} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    if(AYANA_MODULE_OUTPUT_DIR)
        set_target_properties(${name} PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY ${AYANA_MODULE_OUTPUT_DIR}
            RUNTIME_OUTPUT_DIRECTORY ${AYANA_MODULE_OUTPUT_DIR})
    endif()
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /EHsc /utf-8)
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra)
    endif()
endfunction()
