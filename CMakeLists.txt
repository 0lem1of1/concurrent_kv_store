cmake_minimum_required(VERSION 3.25)
project(concurrent_kv_store CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CKV_BUILD_TESTS "Build unit/stress tests" ON)
option(CKV_BUILD_BENCH "Build benchmarks" ON)
option(CKV_BUILD_TOOLS "Build CLI tools" ON)
option(CKV_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(CKV_ENABLE_ASAN_UBSAN "Enable Address+UndefinedBehaviorSanitizer" OFF)

add_library(ckv INTERFACE)
target_include_directories(ckv INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_options(ckv INTERFACE
    -Wall -Wextra -Wpedantic -Werror
)
target_link_libraries(ckv INTERFACE pthread)

if(CKV_ENABLE_TSAN)
    target_compile_options(ckv INTERFACE -fsanitize=thread -g -O1)
    target_link_options(ckv INTERFACE -fsanitize=thread)
endif()

if(CKV_ENABLE_ASAN_UBSAN)
    target_compile_options(ckv INTERFACE -fsanitize=address,undefined -g -O1 -fno-omit-frame-pointer)
    target_link_options(ckv INTERFACE -fsanitize=address,undefined)
endif()

if(CKV_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(CKV_BUILD_BENCH)
    add_subdirectory(bench)
endif()

if(CKV_BUILD_TOOLS)
    add_subdirectory(tools)
endif()
