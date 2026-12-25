file(GLOB_RECURSE HOST_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")
file(GLOB_RECURSE HOST_MODULES CONFIGURE_DEPENDS "src/*.ixx")

add_executable(window_cast_host ${HOST_SOURCES})

target_sources(window_cast_host
        PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS src
        FILES ${HOST_MODULES}
)

target_include_directories(window_cast_host PRIVATE src)
target_link_libraries(window_cast_host PRIVATE windowcast_core d3d11 dxgi user32 dwmapi windowsapp json)
