cmake_minimum_required(VERSION 3.14)

project(threadpool
    VERSION 1.0.0
    DESCRIPTION "Header-only modern C++17 thread pool with std::future submit"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Header-only INTERFACE library
# ---------------------------------------------------------------------------
add_library(threadpool INTERFACE)
add_library(threadpool::threadpool ALIAS threadpool)

target_include_directories(threadpool INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)

target_compile_features(threadpool INTERFACE cxx_std_17)

# The pool uses std::thread / std::mutex, which require the platform threads
# library on most toolchains (e.g. pthreads). Propagate it to consumers.
find_package(Threads REQUIRED)
target_link_libraries(threadpool INTERFACE Threads::Threads)

# ---------------------------------------------------------------------------
# Tests and examples (only when this is the top-level project, by default)
# ---------------------------------------------------------------------------
option(BUILD_TESTING "Build the unit tests and examples" ON)

if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()

    # Warning flags applied only to our own targets, not exported to consumers.
    if(MSVC)
        set(THREADPOOL_WARNINGS /W4 /permissive-)
    else()
        set(THREADPOOL_WARNINGS -Wall -Wextra -Wpedantic)
    endif()

    add_executable(test_thread_pool tests/test_thread_pool.cpp)
    target_link_libraries(test_thread_pool PRIVATE threadpool)
    target_compile_options(test_thread_pool PRIVATE ${THREADPOOL_WARNINGS})
    add_test(NAME thread_pool_tests COMMAND test_thread_pool)

    add_executable(parallel_map examples/parallel_map.cpp)
    target_link_libraries(parallel_map PRIVATE threadpool)
    target_compile_options(parallel_map PRIVATE ${THREADPOOL_WARNINGS})
    add_test(NAME example_parallel_map COMMAND parallel_map)
endif()
