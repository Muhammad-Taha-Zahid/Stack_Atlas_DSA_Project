cmake_minimum_required(VERSION 3.16)
project(stackatlas CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# every .cpp in src except main goes into one library
file(GLOB CORE_SOURCES src/*.cpp)
list(REMOVE_ITEM CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)

if(CORE_SOURCES)
  add_library(core ${CORE_SOURCES})
  target_include_directories(core PUBLIC src)
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
  add_executable(build_index src/main.cpp)
  if(CORE_SOURCES)
    target_link_libraries(build_index core)
  endif()
endif()  


# tests, GoogleTest is downloaded by CMake the first time
file(GLOB TEST_SOURCES tests/*.cpp)

if(TEST_SOURCES)
  enable_testing()
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  add_executable(run_tests ${TEST_SOURCES})
  target_link_libraries(run_tests GTest::gtest_main)
  if(CORE_SOURCES)
    target_link_libraries(run_tests core)
  endif()

  include(GoogleTest)
  gtest_discover_tests(run_tests)
endif()