cmake_minimum_required(VERSION 3.14)
project(TinyMDNS LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(TINYMDNS_USE_ARDUINO_EMULATOR "Fetch and link the Arduino Emulator" OFF)
option(TINYMDNS_BUILD_EXAMPLES "Build the examples (requires the Arduino Emulator)" OFF)

set(TINYMDNS_EMULATOR_GIT_REPOSITORY "https://github.com/pschatzmann/arduino-emulator.git"
    CACHE STRING "Git repository of the Arduino Emulator")
set(TINYMDNS_EMULATOR_GIT_TAG "main" CACHE STRING "Git tag/branch of the Arduino Emulator")
set(TINYMDNS_EMULATOR_TARGET "arduino_emulator" CACHE STRING "CMake target of the Arduino Emulator")

# Header-only library target
add_library(TinyMDNS INTERFACE)
target_include_directories(TinyMDNS INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(TinyMDNS INTERFACE cxx_std_11)

if(TINYMDNS_USE_ARDUINO_EMULATOR)
  include(FetchContent)
  # mDNS needs no TLS: build the emulator without HTTPS unless the user asks otherwise
  if(NOT DEFINED USE_HTTPS)
    set(USE_HTTPS OFF CACHE BOOL "Https support of the Arduino Emulator" FORCE)
  endif()
  FetchContent_Declare(arduino_emulator
    GIT_REPOSITORY ${TINYMDNS_EMULATOR_GIT_REPOSITORY}
    GIT_TAG        ${TINYMDNS_EMULATOR_GIT_TAG}
  )
  FetchContent_MakeAvailable(arduino_emulator)
  target_link_libraries(TinyMDNS INTERFACE ${TINYMDNS_EMULATOR_TARGET})
endif()

if(TINYMDNS_BUILD_EXAMPLES AND TINYMDNS_USE_ARDUINO_EMULATOR)
  if(COMMAND arduino_sketch)
    # provided by the Arduino Emulator (compiles .ino as C++)
    arduino_sketch(TinyMDNS_basic examples/basic/basic.ino)
  else()
    add_executable(TinyMDNS_basic examples/basic/basic.ino)
    set_source_files_properties(examples/basic/basic.ino PROPERTIES LANGUAGE CXX)
    target_link_libraries(TinyMDNS_basic ${TINYMDNS_EMULATOR_TARGET})
  endif()
  target_link_libraries(TinyMDNS_basic TinyMDNS)
endif()

# Tests (always enabled, using Google Test)
add_subdirectory(test)
