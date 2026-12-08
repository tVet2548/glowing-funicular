cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(FFmpegApiExtended VERSION 2.4.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE include src)
target_compile_definitions(${PROJECT_NAME} PRIVATE FFMPEG_API_EXPORTING) # Windows: dllexport for the public classes

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
endif()
add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

include(cmake/ffmpeg.cmake)
ffmpeg_link(${PROJECT_NAME}) # prebuilt static FFmpeg + x264 from scripts/build-ffmpeg.sh

setup_geode_mod(${PROJECT_NAME})
