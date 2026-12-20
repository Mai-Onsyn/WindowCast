find_package(JNI REQUIRED)

file(GLOB_RECURSE JNI_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_library(window_cast_jni SHARED ${JNI_SOURCES})

target_include_directories(window_cast_jni PRIVATE
        src
        src/include
        ${JNI_INCLUDE_DIRS}
)

target_link_libraries(window_cast_jni PRIVATE
        windowcast_core
        ${JNI_LIBRARIES}
)
