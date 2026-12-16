# CMakeLists.txt - builds the C++ engine ("stackatlas") and the test programs (tests/test_*.cpp).
#   cmake -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build --config Release
cmake_minimum_required(VERSION 3.16)
project(stackatlas CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
find_package(Threads REQUIRED)
find_package(ZLIB)

add_executable(stackatlas programs/stackatlas.cpp)
set(targets stackatlas)
file(GLOB test_files ${CMAKE_SOURCE_DIR}/tests/test_*.cpp)
foreach(test_file ${test_files})
  get_filename_component(test_name ${test_file} NAME_WE)
  add_executable(${test_name} ${test_file})
  list(APPEND targets ${test_name})
endforeach()
foreach(target ${targets})
  target_link_libraries(${target} Threads::Threads)
  if(ZLIB_FOUND)
    target_link_libraries(${target} ZLIB::ZLIB)
  else()
    # Without zlib, .gz files cannot be read: extract Posts.xml first.
    target_compile_definitions(${target} PRIVATE STACKATLAS_NO_ZLIB)
  endif()
endforeach()
# Put the programs in the project folder, where api/main.py looks for ./stackatlas
set_target_properties(${targets} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}
                      RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_SOURCE_DIR})
