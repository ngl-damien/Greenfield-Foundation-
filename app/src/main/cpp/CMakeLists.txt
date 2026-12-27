cmake_minimum_required(VERSION 3.22.1)
project(ngl_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(NATIVE_APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")

# The same evidence-gated world catalog used by the host reference tests is
# linked into the Android runtime. Test executables remain host-only.
set(NGL_WORLD_BUILD_TESTS OFF CACHE BOOL "Disable host tests in the Android app build" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../world"
                 "${CMAKE_CURRENT_BINARY_DIR}/world")

add_library(ngl_native SHARED
    main.cpp
    "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c"
)

target_include_directories(ngl_native PRIVATE "${NATIVE_APP_GLUE_DIR}")
target_link_libraries(ngl_native android log ngl_world_runtime)
