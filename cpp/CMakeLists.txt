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