# TinyMDNS Test Suite

This directory contains comprehensive unit tests for the TinyMDNS library using Google Test (GTest).

## Test Coverage

The test suite covers all major aspects of the TinyMDNS library:

### Lifecycle Tests (7 tests)
- Constructor with valid IP address
- Constructor with invalid (0.0.0.0) IP address
- `begin()` with valid hostname
- `begin()` with NULL hostname
- `begin()` with empty hostname
- `end()` method
- `end()` before `begin()`
- `begin()` with custom TTL

### Hostname and Instance Name Tests (6 tests)
- `setHostname()` basic operation
- `setHostname()` with NULL
- `setHostname()` with empty string
- `setInstanceName()` basic operation
- `setInstanceName()` with NULL
- `setInstanceName()` with empty string

### Service Registration Tests (10 tests)
- `addService()` basic operation
- `addService()` with NULL service name
- `addService()` with NULL protocol
- `addService()` with zero port
- `addService()` with custom instance name
- `addService()` updating existing service
- Adding multiple services
- `removeService()` basic operation
- `removeService()` when service not found
- `removeService()` with wrong protocol

### TXT Record Tests (8 tests)
- `addServiceTxt()` basic operation
- `addServiceTxt()` with NULL key
- `addServiceTxt()` with NULL value
- `addServiceTxt()` when service not found
- `addServiceTxt()` updating existing record
- Adding multiple TXT records
- Accessing TXT records via accessors
- Edge cases for TXT operations

### Query Result Accessor Tests (8 tests)
- `hostname()` with invalid index
- `instanceName()` with invalid index
- `IP()` with invalid index
- `port()` with invalid index
- `numTxt()` with invalid index
- `txtKey()` with invalid indices
- `txtValue()` with invalid indices
- `txt()` with NULL key

### Update Method Tests (2 tests)
- `update()` when not running
- `update()` when running

### String Utility Tests (6 tests)
- String basic operations (concatenation, equality)
- Case-insensitive comparison
- `startsWith()` functionality
- `endsWith()` functionality
- `indexOf()` functionality
- `substring()` functionality

### IPAddress Tests (3 tests)
- IPAddress equality comparison
- IPAddress indexing (byte access)
- IPAddress zero (0.0.0.0)

**Total: 50+ test cases**

## Building and Running Tests

### Prerequisites
- CMake 3.10 or later
- C++11 compatible compiler
- Google Test (automatically downloaded via CMake FetchContent)

### Build Instructions

```bash
# From the TinyMDNS root directory
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

### Run Tests with Verbose Output

```bash
# Run with detailed output
cmake --build build
ctest --test-dir build --verbose

# Or run the test executable directly
./build/test/tinymdns_tests
```

### Run Specific Tests

```bash
# List all tests
./build/test/tinymdns_tests --gtest_list_tests

# Run a specific test suite
./build/test/tinymdns_tests --gtest_filter=TinyMDNSTest.BeginSuccess

# Run all tests matching a pattern
./build/test/tinymdns_tests --gtest_filter=*Service*
```

## Test Architecture

### Mock Objects
The tests include mock implementations of:
- **UDP**: Abstract UDP interface with mock methods
- **IPAddress**: IPv4 address handling
- **String**: Arduino String class simulation

### Test Fixture
`TinyMDNSTest` provides:
- `TestUDP`: A concrete UDP implementation for testing
- `test_ip`: A valid test IP address (192.168.1.50)
- `SetUp()`: Resets test state before each test

### No Network Required
All tests use mock UDP objects and don't require:
- Network connectivity
- Actual WiFi configuration
- Hardware
- Real multicast traffic

## Test Methodology

### Input Validation Tests
Tests verify that invalid inputs are properly rejected:
- NULL pointers
- Empty strings
- Invalid parameters (0 port, etc.)

### State Transition Tests
Tests verify correct behavior through lifecycle:
- Construction → begin() → update() → end()
- Service registration before and after begin()

### Boundary Tests
Tests check edge cases:
- Invalid array indices
- Empty collections
- Minimum/maximum values

### Integration Tests
Tests verify interaction between components:
- Multiple services and TXT records
- State changes during operation

## Coverage Goals

The test suite aims for:
- **Line Coverage**: >90% of public API code
- **Branch Coverage**: >85% of control flow
- **Edge Cases**: All documented constraints and limits

## Adding New Tests

To add a new test:

1. Add a test method to the `TinyMDNSTest` fixture:
```cpp
TEST_F(TinyMDNSTest, DescriptiveTestName) {
  TinyMDNS mdns(udp, test_ip);
  // Test setup and execution
  EXPECT_TRUE(mdns.begin("test"));
  // Assertions
}
```

2. Use GTest assertions:
   - `EXPECT_TRUE()` / `EXPECT_FALSE()`
   - `EXPECT_EQ()` / `EXPECT_NE()`
   - `EXPECT_STREQ()` / `EXPECT_STRCASEEQ()`
   - `EXPECT_THROW()` for exceptions

3. Rebuild and run tests:
```bash
cmake --build build
ctest --test-dir build --verbose
```

## Continuous Integration

This test suite is designed to run in CI/CD environments:
- Exit code 0 on all tests passing
- Exit code 1 on any test failure
- Detailed output for debugging
- No external dependencies beyond Google Test

## Known Limitations

1. **No Network Testing**: Tests don't send actual mDNS packets
2. **Single-Threaded**: Tests run sequentially; not thread-safe
3. **Platform-Specific**: String class is simplified for testing
4. **No Arduino Hardware**: Designed for desktop testing only

## Future Improvements

- Integration tests with real network packets
- Performance benchmarks
- Fuzz testing for robustness
- Code coverage metrics
- Automated test report generation
