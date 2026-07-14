include(FetchContent)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
)
FetchContent_MakeAvailable(googletest)

add_subdirectory(unit)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/stress/CMakeLists.txt)
    add_subdirectory(stress)
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/crash/CMakeLists.txt)
    add_subdirectory(crash)
endif()
