cmake_minimum_required(VERSION 3.20)
project(lob_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LOB_CHECK_INVARIANTS "Check full-book invariants after every event (off in bench)" ON)

add_library(lob INTERFACE)
target_include_directories(lob INTERFACE include)
target_compile_definitions(lob INTERFACE LOB_CHECK_INVARIANTS=$<BOOL:${LOB_CHECK_INVARIANTS}>)
target_compile_options(lob INTERFACE -Wall -Wextra -Wpedantic -Werror)

enable_testing()
include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0
  GIT_SHALLOW TRUE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_executable(unit_tests
  tests/unit/test_events.cpp
  tests/unit/test_storage_map.cpp
  tests/unit/test_snapshot.cpp
  tests/unit/test_invariants.cpp)
target_link_libraries(unit_tests PRIVATE lob GTest::gtest_main GTest::gmock)
gtest_discover_tests(unit_tests)
