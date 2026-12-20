file(GLOB_RECURSE HOST_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(window_cast_host ${HOST_SOURCES})

target_include_directories(window_cast_host PRIVATE src)
target_link_libraries(window_cast_host PRIVATE windowcast_core)
