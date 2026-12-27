# Third-party libraries for the native build.
#
# Targets defined here are global; which modules may use them is controlled by
# each module's target_link_libraries():
#   json -> core / host / jni
#   glfw -> jni only
#   glad -> jni only
#   turbojpeg -> core (transitively host / jni), static link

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
# libjpeg-turbo 3.2.2 (TurboJPEG API, Windows x64 static lib, vendored)
#   usage: #include <turbojpeg.h> ; link turbojpeg
#   static link so the exe / jni dll have no extra runtime DLL dependency
# ----------------------------------------------------------------------------
add_library(turbojpeg STATIC IMPORTED GLOBAL)
set_target_properties(turbojpeg PROPERTIES
        IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/libjpeg-turbo/lib/turbojpeg-static.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/libjpeg-turbo/include"
)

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
