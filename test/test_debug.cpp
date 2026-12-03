/**
 * @file test_debug.cpp
 * @brief Debug test to understand why begin() fails
 */

#include <gtest/gtest.h>
#include <Arduino.h>
#include <WiFiUdp.h>
#include <IPAddress.h>
#include <iostream>

#define TINY_MDNS_MAX_PACKET 512
#include "../src/TinyMDNS.h"

TEST(DebugTest, WiFiUDPBasic) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  
  std::cout << "IP address: " << test_ip << std::endl;
  std::cout << "IP as uint32: " << (uint32_t)test_ip << std::endl;
  
  // Try to begin multicast
  uint8_t result = udp.beginMulticast(IPAddress(224, 0, 0, 251), 5353);
  std::cout << "beginMulticast result: " << (int)result << std::endl;
  
  if (result) {
    std::cout << "Multicast binding successful!" << std::endl;
    udp.stop();
  } else {
    std::cout << "Multicast binding failed!" << std::endl;
  }
}

TEST(DebugTest, TinyMDNSBegin) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  
  std::cout << "Priming UDP with a bind..." << std::endl;
  uint8_t prime_result = udp.begin(5354);  // Try a different port first
  std::cout << "Prime result: " << (int)prime_result << std::endl;
  if (prime_result) {
    udp.stop();
  }
  
  TinyMDNS mdns(udp, test_ip);
  
  std::cout << "Calling mdns.begin('test')" << std::endl;
  std::cout << "UDP pointer: " << &udp << std::endl;
  std::cout << "IP address: " << test_ip << std::endl;
  std::cout << "IP as uint32: " << (uint32_t)test_ip << std::endl;
  
  // Now try via TinyMDNS directly
  bool result = mdns.begin("test");
  std::cout << "mdns.begin result: " << result << std::endl;
  std::cout << "mdns.isRunning result: " << mdns.isRunning() << std::endl;
  
  if (result) {
    mdns.end();
  }
}

TEST(DebugTest, TwoBindingsOnSameUDP) {
  WiFiUDP udp;
  
  std::cout << "First binding:" << std::endl;
  uint8_t result1 = udp.beginMulticast(IPAddress(224, 0, 0, 251), 5353);
  std::cout << "First result: " << (int)result1 << std::endl;
  
  std::cout << "Stopping..." << std::endl;
  udp.stop();
  
  std::cout << "Second binding on same UDP:" << std::endl;
  uint8_t result2 = udp.beginMulticast(IPAddress(224, 0, 0, 251), 5353);
  std::cout << "Second result: " << (int)result2 << std::endl;
  
  if (result2) {
    udp.stop();
  }
}
