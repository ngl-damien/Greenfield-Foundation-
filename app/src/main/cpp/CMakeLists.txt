cmake_minimum_required(VERSION 3.22.1)
project(ngl_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(NATIVE_APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")

add_library(ngl_native SHARED
    main.cpp
    "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c"
)

target_include_directories(ngl_native PRIVATE "${NATIVE_APP_GLUE_DIR}")
target_link_libraries(ngl_native android log)
