file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")
file(GLOB_RECURSE CORE_MODULES CONFIGURE_DEPENDS "src/*.ixx")

add_library(windowcast_core STATIC ${CORE_SOURCES})

target_sources(windowcast_core
        PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS src
        FILES ${CORE_MODULES}
)

target_include_directories(windowcast_core PUBLIC src)

target_link_libraries(windowcast_core PUBLIC ws2_32 json turbojpeg)
