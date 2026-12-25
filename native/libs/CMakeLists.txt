# Third-party libraries for the native build.
#
# Targets defined here are global; which modules may use them is controlled by
# each module's target_link_libraries():
#   json -> core / host / jni
#   glfw -> jni only
#   glad -> jni only

# ----------------------------------------------------------------------------
# nlohmann/json 3.12.0 (single header)
#   usage: #include <json.hpp>
# ----------------------------------------------------------------------------
add_library(json INTERFACE)
target_include_directories(json INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

# ----------------------------------------------------------------------------
# glad (OpenGL loader) - jni only
# ----------------------------------------------------------------------------
if (NOT TARGET glad)
    add_subdirectory(glad)
endif ()

# ----------------------------------------------------------------------------
# GLFW 3.3.8 - jni only
# ----------------------------------------------------------------------------
if (NOT TARGET glfw)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    add_subdirectory(glfw-3.3.8)
endif ()
