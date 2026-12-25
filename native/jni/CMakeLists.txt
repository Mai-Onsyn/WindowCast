find_package(JNI REQUIRED)
find_package(OpenGL REQUIRED)

file(GLOB_RECURSE JNI_SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")
file(GLOB_RECURSE JNI_MODULES CONFIGURE_DEPENDS "src/*.ixx")

add_library(window_cast_jni SHARED ${JNI_SOURCES})

target_sources(window_cast_jni
        PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS src
        FILES ${JNI_MODULES}
)

target_include_directories(window_cast_jni PRIVATE
        src
        src/include
        ${JNI_INCLUDE_DIRS}
)

target_link_libraries(window_cast_jni PRIVATE
        windowcast_core
        ${JNI_LIBRARIES}
        json
        glfw
        glad
        OpenGL::GL
)
