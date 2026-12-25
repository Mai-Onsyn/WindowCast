cmake_minimum_required(VERSION 4.0)
project(WindowCastNative LANGUAGES CXX)

if (NOT WIN32)
    message(FATAL_ERROR "WindowCast native code currently targets Windows only.")
endif ()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(OUT_DIR "${CMAKE_SOURCE_DIR}/binaries")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${OUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach (cfg IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${OUT_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${cfg} "${OUT_DIR}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
endforeach ()

if (MSVC)
    add_compile_options(/utf-8)
endif ()

add_subdirectory(libs)
add_subdirectory(core)
add_subdirectory(host)
add_subdirectory(jni)
