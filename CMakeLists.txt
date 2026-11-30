cmake_minimum_required(VERSION 3.14)
project(nodebud CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(NB_SOURCES
  core/json.cpp core/tasks.cpp core/standard.cpp core/eden_core.cpp core/eden_grow.cpp
  core/eden_memory.cpp core/eden_chem.cpp core/eden_dna.cpp core/eden_myelin.cpp core/race.cpp core/capi.cpp)

# the shared library Python loads with ctypes
add_library(nodebud SHARED ${NB_SOURCES})
target_include_directories(nodebud PUBLIC core)
target_compile_definitions(nodebud PRIVATE NB_BUILD)
set_target_properties(nodebud PROPERTIES CXX_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)
target_link_libraries(nodebud PRIVATE Threads::Threads)

# mechanism tests
add_executable(nodebud_tests tests/test_core.cpp ${NB_SOURCES})
target_include_directories(nodebud_tests PRIVATE core)
target_link_libraries(nodebud_tests PRIVATE Threads::Threads)

# a plain C program that drives the engine through the C API
add_executable(c_demo examples/c_demo.c)
target_link_libraries(c_demo PRIVATE nodebud)
