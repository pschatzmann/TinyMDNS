cmake_minimum_required(VERSION 3.10)

# Google Test configuration
include(FetchContent)

# Fetch Google Test
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.13.0.zip
  DOWNLOAD_EXTRACT_TIMESTAMP ON
)

# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(googletest)

# Enable CTest
enable_testing()

# Add the test executable
add_executable(
  tinymdns_tests
  test_TinyMDNS.cpp
)

# Link against TinyMDNS interface and Google Test
target_link_libraries(
  tinymdns_tests
  PRIVATE
  TinyMDNS
  gtest_main
  gmock
)

# Add test to CTest
add_test(
  NAME TinyMDNSTests
  COMMAND tinymdns_tests
)

# Set test properties
set_target_properties(tinymdns_tests PROPERTIES
  CXX_STANDARD 11
  CXX_STANDARD_REQUIRED ON
)

# Add debug test executable
add_executable(
  debug_test
  test_debug.cpp
)

# Link against TinyMDNS interface and Google Test
target_link_libraries(
  debug_test
  PRIVATE
  TinyMDNS
  gtest_main
  gmock
)

# Set test properties
set_target_properties(debug_test PROPERTIES
  CXX_STANDARD 11
  CXX_STANDARD_REQUIRED ON
)

