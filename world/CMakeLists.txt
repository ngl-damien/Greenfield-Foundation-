cmake_minimum_required(VERSION 3.16)
project(ngl_world_runtime LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NGL_WORLD_BUILD_TESTS "Build host-side world runtime tests" ON)

add_library(ngl_world_runtime
    src/world.cpp
    src/event_store.cpp
    src/institutional_world.cpp
    src/world_history.cpp
    src/world_history_view.cpp
    src/world_navigation.cpp
    src/world_submission.cpp
    src/world_submission_inbox.cpp
)
target_include_directories(ngl_world_runtime PUBLIC include)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ngl_world_runtime PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(NGL_WORLD_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)

    add_executable(ngl_world_runtime_tests tests/world_test.cpp)
    target_link_libraries(ngl_world_runtime_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_runtime_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_runtime_tests COMMAND ngl_world_runtime_tests)

    add_executable(ngl_institutional_world_tests tests/institutional_world_test.cpp)
    target_link_libraries(ngl_institutional_world_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_institutional_world_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME institutional_world_tests COMMAND ngl_institutional_world_tests)

    add_executable(ngl_world_history_tests tests/world_history_test.cpp)
    target_link_libraries(ngl_world_history_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_history_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_history_tests COMMAND ngl_world_history_tests)

    add_executable(ngl_world_history_view_tests tests/world_history_view_test.cpp)
    target_link_libraries(ngl_world_history_view_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_history_view_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_history_view_tests COMMAND ngl_world_history_view_tests)

    add_executable(ngl_world_navigation_tests tests/world_navigation_test.cpp)
    target_link_libraries(ngl_world_navigation_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_navigation_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_navigation_tests COMMAND ngl_world_navigation_tests)

    add_executable(ngl_world_submission_queue_tests tests/world_submission_queue_test.cpp)
    target_link_libraries(ngl_world_submission_queue_tests PRIVATE ngl_world_runtime Threads::Threads)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_submission_queue_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_submission_queue_tests COMMAND ngl_world_submission_queue_tests)

    add_executable(ngl_world_submission_inbox_tests tests/world_submission_inbox_test.cpp)
    target_link_libraries(ngl_world_submission_inbox_tests PRIVATE ngl_world_runtime Threads::Threads)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_submission_inbox_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_submission_inbox_tests COMMAND ngl_world_submission_inbox_tests)

    add_executable(ngl_world_submission_tests tests/world_submission_test.cpp)
    target_link_libraries(ngl_world_submission_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_world_submission_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME world_submission_tests COMMAND ngl_world_submission_tests)

    add_executable(ngl_rgba_surface_tests tests/rgba_surface_test.cpp)
    target_link_libraries(ngl_rgba_surface_tests PRIVATE ngl_world_runtime)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ngl_rgba_surface_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME rgba_surface_tests COMMAND ngl_rgba_surface_tests)
endif()
