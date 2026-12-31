/**
 * @file test_TinyMDNS.cpp
 * @brief Integration tests for TinyMDNS using the Arduino Emulator.
 * 
 * Tests the core functionality of the TinyMDNS class using the real
 * Arduino Emulator network stack, providing true integration testing without mocks.
 *
 * Tests cover:
 * - Lifecycle (construction, begin, end)
 * - Service registration and management
 * - TXT record handling
 * - Query result accessors
 * - Network operations via the emulator
 */

#include <gtest/gtest.h>
#include <Arduino.h>
#include <WiFiUdp.h>
#include <IPAddress.h>

#define TINY_MDNS_MAX_PACKET 512
#include "../src/TinyMDNS.h"

// Test fixture
class TinyMDNSTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Initialize the emulator environment for each test
    delay(10);  // Let the system settle
  }

  void TearDown() override {
    // Cleanup after each test
    delay(10);
  }
};

// ========================================================================
// Lifecycle Tests
// ========================================================================

TEST_F(TinyMDNSTest, ConstructorValidIP) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, ConstructorInvalidIP) {
  WiFiUDP udp;
  IPAddress invalid_ip(0, 0, 0, 0);
  TinyMDNS mdns(udp, invalid_ip);
  EXPECT_FALSE(mdns.begin("test"));
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, SetIPAfterConstructor) {
  WiFiUDP udp;
  TinyMDNS mdns(udp);
  EXPECT_FALSE(mdns.begin("test"));  // no address yet
  EXPECT_FALSE(mdns.isRunning());
  EXPECT_FALSE(mdns.setIP(IPAddress(0, 0, 0, 0)));
  EXPECT_FALSE(mdns.begin("test"));
  EXPECT_TRUE(mdns.setIP(IPAddress(192, 168, 1, 100)));
  EXPECT_TRUE(mdns.begin("test"));
  EXPECT_TRUE(mdns.isRunning());
}

/// Records the packets which are sent
class RecordingUDP : public WiFiUDP {
 public:
  std::string sent;
  std::string incoming;  // the next packet to be received
  size_t pos = 0;
  uint8_t beginMulticast(IPAddress, uint16_t) override { return 1; }
  void stop() override {}
  int parsePacket() override {
    pos = 0;
    return static_cast<int>(incoming.size());
  }
  int available() override { return static_cast<int>(incoming.size() - pos); }
  int read() override { return pos < incoming.size() ? static_cast<uint8_t>(incoming[pos++]) : -1; }
  int read(unsigned char* data, size_t len) override {
    size_t n = std::min(len, incoming.size() - pos);
    memcpy(data, incoming.data() + pos, n);
    incoming.clear();
    pos = 0;
    return static_cast<int>(n);
  }
  IPAddress remoteIP() override { return IPAddress(192, 168, 1, 7); }
  uint16_t remotePort() override { return 5353; }
  int beginPacket(IPAddress, uint16_t) override { sent.clear(); return 1; }
  size_t write(const uint8_t* data, size_t len) override {
    sent.append(reinterpret_cast<const char*>(data), len);
    return len;
  }
  int endPacket() override { return 1; }
};

/// Encodes a name with the dns labels
static std::string dnsName(const std::string& name) {
  std::string out;
  size_t start = 0;
  while (start < name.size()) {
    size_t end = std::min(name.find('.', start), name.size());
    out += static_cast<char>(end - start);
    out += name.substr(start, end - start);
    start = end + 1;
  }
  return out + std::string(1, 0);
}

static std::string ptrQuery(const std::string& name, uint8_t type = 12) {
  std::string q("\0\0\0\0\0\1\0\0\0\0\0\0", 12);
  q += dnsName(name);
  q += std::string(1, 0) + static_cast<char>(type) + std::string("\0\1", 2);
  return q;
}

static bool contains(const std::string& data, const std::string& part) {
  return data.find(part) != std::string::npos;
}

TEST_F(TinyMDNSTest, SubtypeInvalid) {
  WiFiUDP udp;
  TinyMDNS mdns(udp, IPAddress(192, 168, 1, 100));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", "universal"));  // no service
  EXPECT_TRUE(mdns.addService("ipp", "tcp", 631));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", nullptr));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", ""));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", "_"));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", "a.b"));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "tcp", std::string(63, 'x').c_str()));
  EXPECT_FALSE(mdns.addServiceSubtype("ipp", "udp", "universal"));
  EXPECT_TRUE(mdns.addServiceSubtype("ipp", "tcp", std::string(62, 'x').c_str()));
}

TEST_F(TinyMDNSTest, SubtypeIsAnsweredAndAnnounced) {
  const std::string universal = dnsName("_universal._sub._ipp._tcp.local");
  const std::string print = dnsName("_print._sub._ipp._tcp.local");
  const std::string regular = dnsName("_ipp._tcp.local");
  // the PTR record: name, type, class, ttl, length, instance
  const std::string instance = dnsName("test._ipp._tcp.local");
  const std::string ptr = universal + std::string("\0\x0C\0\1\0\0\x11\x94\0", 9) +
                          static_cast<char>(instance.size()) + instance;
  RecordingUDP udp;
  TinyMDNS mdns(udp, IPAddress(192, 168, 1, 100));
  ASSERT_TRUE(mdns.begin("test"));
  mdns.addService("ipp", "tcp", 631);
  mdns.addServiceTxt("ipp", "tcp", "rp", "ipp/print");
  EXPECT_TRUE(mdns.addServiceSubtype("ipp", "tcp", "universal"));
  EXPECT_TRUE(mdns.addServiceSubtype("ipp", "tcp", "_Universal"));  // already there
  EXPECT_TRUE(mdns.addServiceSubtype("_ipp", "_tcp", "print"));

  mdns.update();  // announcement
  EXPECT_EQ(udp.sent[7], 6);  // A, PTR, SRV, TXT and 2 subtypes
  EXPECT_TRUE(contains(udp.sent, ptr));
  EXPECT_TRUE(contains(udp.sent, print));

  auto ask = [&](const std::string& query) {
    udp.sent.clear();
    udp.incoming = query;
    mdns.update();
    return udp.sent;
  };
  std::string answer = ask(ptrQuery("_UNIVERSAL._sub._ipp._tcp.local"));
  EXPECT_EQ(answer.size() > 7 ? answer[7] : 0, 4);  // PTR, SRV, TXT, A
  EXPECT_TRUE(contains(answer, ptr));
  EXPECT_TRUE(contains(answer, "rp=ipp/print"));
  EXPECT_TRUE(contains(answer, std::string("\xC0\xA8\x01\x64", 4)));
  EXPECT_FALSE(contains(answer, print));
  // the regular query does not contain the subtypes
  answer = ask(ptrQuery("_ipp._tcp.local"));
  EXPECT_TRUE(contains(answer, regular));
  EXPECT_FALSE(contains(answer, universal));
  // unknown subtype, wrong record type, removed service
  EXPECT_EQ(ask(ptrQuery("_other._sub._ipp._tcp.local")), "");
  EXPECT_EQ(ask(ptrQuery("_universal._sub._ipp._tcp.local", 16)), "");
  EXPECT_TRUE(mdns.removeService("ipp", "tcp"));
  mdns.update();
  EXPECT_EQ(ask(ptrQuery("_universal._sub._ipp._tcp.local")).find(universal), std::string::npos);
}

/// Keeps all sent packets
class PacketsUDP : public RecordingUDP {
 public:
  std::vector<std::string> packets;
  int endPacket() override { packets.push_back(sent); return 1; }
};

/// True if the packet has a record with the name, type and ttl (names are not compressed)
static bool hasRecord(const std::string& packet, const std::string& name, uint8_t type, uint32_t ttl) {
  size_t pos = 12;
  int count = (static_cast<uint8_t>(packet[6]) << 8) | static_cast<uint8_t>(packet[7]);
  auto byte = [&](size_t i) { return static_cast<uint32_t>(static_cast<uint8_t>(packet.at(i))); };
  for (int i = 0; i < count; i++) {
    size_t start = pos;
    while (byte(pos)) pos += byte(pos) + 1;
    pos++;
    uint32_t t = byte(pos + 4) << 24 | byte(pos + 5) << 16 | byte(pos + 6) << 8 | byte(pos + 7);
    if (packet.substr(start, pos - start) == dnsName(name) && byte(pos + 1) == type && t == ttl) return true;
    pos += 10 + (byte(pos + 8) << 8 | byte(pos + 9));
  }
  return false;
}

TEST_F(TinyMDNSTest, RemoveServiceSendsGoodbye) {
  PacketsUDP udp;
  TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));
  mdns.addService("http", "tcp", 80);
  mdns.addService("ipp", "tcp", 631);
  mdns.addServiceSubtype("ipp", "tcp", "universal");
  ASSERT_TRUE(mdns.begin("dev"));
  mdns.update();
  ASSERT_EQ(udp.packets.size(), 1u);
  EXPECT_TRUE(hasRecord(udp.packets[0], "_ipp._tcp.local", 12, 4500));
  udp.packets.clear();

  EXPECT_TRUE(mdns.removeService("ipp", "tcp"));
  ASSERT_EQ(udp.packets.size(), 1u);
  const std::string& p = udp.packets[0];
  EXPECT_TRUE(hasRecord(p, "_ipp._tcp.local", 12, 0));
  EXPECT_TRUE(hasRecord(p, "_universal._sub._ipp._tcp.local", 12, 0));
  EXPECT_TRUE(hasRecord(p, "dev._ipp._tcp.local", 33, 0));
  EXPECT_TRUE(hasRecord(p, "dev._ipp._tcp.local", 16, 0));
  // the other service and the address stay valid
  EXPECT_FALSE(hasRecord(p, "_http._tcp.local", 12, 0));
  EXPECT_FALSE(hasRecord(p, "dev.local", 1, 0));
}

TEST_F(TinyMDNSTest, EndSendsGoodbyeOnce) {
  PacketsUDP udp;
  TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));
  mdns.addService("http", "tcp", 80);
  mdns.end();
  EXPECT_FALSE(mdns.removeService("ipp", "tcp"));
  EXPECT_TRUE(udp.packets.empty());  // not running: nothing to say goodbye to

  ASSERT_TRUE(mdns.begin("dev"));
  mdns.end();
  ASSERT_EQ(udp.packets.size(), 2u);
  EXPECT_TRUE(hasRecord(udp.packets[0], "_http._tcp.local", 12, 0));
  EXPECT_TRUE(hasRecord(udp.packets[1], "dev.local", 1, 0));
  mdns.end();
  EXPECT_EQ(udp.packets.size(), 2u);
}

TEST_F(TinyMDNSTest, RenameSendsGoodbye) {
  PacketsUDP udp;
  TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));
  mdns.addService("http", "tcp", 80);
  mdns.addService("Printer", "ipp", "tcp", 631);
  ASSERT_TRUE(mdns.begin("old"));

  mdns.setHostname("old");
  EXPECT_TRUE(udp.packets.empty());  // no change
  mdns.setHostname("new");
  ASSERT_EQ(udp.packets.size(), 2u);  // Printer keeps its name
  EXPECT_TRUE(hasRecord(udp.packets[0], "old._http._tcp.local", 33, 0));
  EXPECT_TRUE(hasRecord(udp.packets[1], "old.local", 1, 0));

  udp.packets.clear();
  mdns.setInstanceName("Kitchen");
  ASSERT_EQ(udp.packets.size(), 1u);
  EXPECT_TRUE(hasRecord(udp.packets[0], "new._http._tcp.local", 33, 0));

  udp.packets.clear();
  mdns.addService("Printer", "ipp", "tcp", 632);
  EXPECT_TRUE(udp.packets.empty());  // same name
  mdns.addService("Printer 2", "ipp", "tcp", 632);
  ASSERT_EQ(udp.packets.size(), 1u);
  EXPECT_TRUE(hasRecord(udp.packets[0], "Printer._ipp._tcp.local", 33, 0));
}

TEST_F(TinyMDNSTest, ClientHandlesGoodbye) {
  PacketsUDP serverUdp, clientUdp;
  TinyMDNS server(serverUdp, IPAddress(192, 168, 1, 7));
  TinyMDNS client(clientUdp, IPAddress(192, 168, 1, 50));
  server.addService("http", "tcp", 80);
  ASSERT_TRUE(server.begin("dev"));
  ASSERT_TRUE(client.begin("client"));
  ASSERT_TRUE(client.startQueryService("http", "tcp"));

  server.update();
  clientUdp.incoming = serverUdp.packets.back();
  ASSERT_EQ(client.pollQueryService(), 1);
  EXPECT_EQ(client.port(0), 80);

  server.removeService("http", "tcp");
  std::string goodbye = serverUdp.packets.back();
  clientUdp.incoming = goodbye;
  EXPECT_EQ(client.pollQueryService(), 0);
  // a goodbye for an unknown service is not a result
  clientUdp.incoming = goodbye;
  EXPECT_EQ(client.pollQueryService(), 0);
}

TEST_F(TinyMDNSTest, SetIPIsAnnounced) {
  RecordingUDP udp;
  TinyMDNS mdns(udp);
  mdns.setIP(IPAddress(192, 168, 1, 100));
  ASSERT_TRUE(mdns.begin("test"));
  mdns.update();
  EXPECT_NE(udp.sent.find(std::string("\xC0\xA8\x01\x64", 4)), std::string::npos);
  // a change is announced immediately, an invalid address is ignored
  EXPECT_TRUE(mdns.setIP(IPAddress(10, 1, 2, 3)));
  EXPECT_FALSE(mdns.setIP(IPAddress(0, 0, 0, 0)));
  udp.sent.clear();
  mdns.update();
  EXPECT_NE(udp.sent.find(std::string("\x0A\x01\x02\x03", 4)), std::string::npos);
}

TEST_F(TinyMDNSTest, BeginSuccess) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_TRUE(mdns.begin("test-device"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, BeginNullHostname) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_FALSE(mdns.begin(nullptr));
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, BeginEmptyHostname) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_FALSE(mdns.begin(""));
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, End) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_TRUE(mdns.begin("test-device"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, EndBeforeBegin) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.end();  // Should not crash
  EXPECT_FALSE(mdns.isRunning());
}

TEST_F(TinyMDNSTest, BeginWithCustomTTL) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_TRUE(mdns.begin("test-device", 300));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, BeginThenRestart) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  EXPECT_TRUE(mdns.begin("device1"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
  EXPECT_FALSE(mdns.isRunning());
  // Restart with different hostname
  EXPECT_TRUE(mdns.begin("device2"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

// ========================================================================
// Hostname and Instance Name Tests
// ========================================================================

TEST_F(TinyMDNSTest, SetHostname) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("original");
  EXPECT_TRUE(mdns.setHostname("updated"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, SetHostnameNull) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("original");
  EXPECT_FALSE(mdns.setHostname(nullptr));
  mdns.end();
}

TEST_F(TinyMDNSTest, SetHostnameEmpty) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("original");
  EXPECT_FALSE(mdns.setHostname(""));
  mdns.end();
}

TEST_F(TinyMDNSTest, SetHostnameMultipleTimes) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.setHostname("device1"));
  EXPECT_TRUE(mdns.setHostname("device2"));
  EXPECT_TRUE(mdns.setHostname("device3"));
  mdns.end();
}

TEST_F(TinyMDNSTest, SetInstanceName) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.setInstanceName("My Device"));
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, SetInstanceNameNull) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.setInstanceName(nullptr));
  mdns.end();
}

TEST_F(TinyMDNSTest, SetInstanceNameEmpty) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.setInstanceName(""));
  mdns.end();
}

TEST_F(TinyMDNSTest, SetInstanceNameMultipleTimes) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.setInstanceName("Device 1"));
  EXPECT_TRUE(mdns.setInstanceName("Device 2"));
  EXPECT_TRUE(mdns.setInstanceName("Device 3"));
  mdns.end();
}

// ========================================================================
// Service Registration Tests
// ========================================================================

TEST_F(TinyMDNSTest, AddServiceBasic) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceNullService) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.addService(nullptr, "tcp", 80));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceNullProto) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.addService("http", nullptr, 80));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceZeroPort) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.addService("http", "tcp", 0));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceWithInstanceName) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("My Server", "http", "tcp", 8080));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceUpdateExisting) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.addService("http", "tcp", 8080));  // Update port
  mdns.end();
}

TEST_F(TinyMDNSTest, AddMultipleServices) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.addService("ssh", "tcp", 22));
  EXPECT_TRUE(mdns.addService("telnet", "tcp", 23));
  EXPECT_TRUE(mdns.addService("ftp", "tcp", 21));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceUDP) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("dns", "udp", 53));
  EXPECT_TRUE(mdns.addService("ntp", "udp", 123));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceWithUnderscore) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  // Should strip underscore
  EXPECT_TRUE(mdns.addService("_http", "_tcp", 80));
  mdns.end();
}

TEST_F(TinyMDNSTest, RemoveService) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.removeService("http", "tcp"));
  mdns.end();
}

TEST_F(TinyMDNSTest, RemoveServiceNotFound) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.removeService("http", "tcp"));
  mdns.end();
}

TEST_F(TinyMDNSTest, RemoveServiceWrongProto) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_FALSE(mdns.removeService("http", "udp"));
  mdns.end();
}

TEST_F(TinyMDNSTest, RemoveMultipleServices) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.addService("ssh", "tcp", 22));
  EXPECT_TRUE(mdns.addService("ftp", "tcp", 21));
  EXPECT_TRUE(mdns.removeService("http", "tcp"));
  EXPECT_TRUE(mdns.removeService("ssh", "tcp"));
  EXPECT_FALSE(mdns.removeService("http", "tcp"));  // Already removed
  mdns.end();
}

// ========================================================================
// TXT Record Tests
// ========================================================================

TEST_F(TinyMDNSTest, AddServiceTxt) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceTxtNullKey) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  EXPECT_FALSE(mdns.addServiceTxt("http", "tcp", nullptr, "value"));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceTxtNullValue) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "empty", nullptr));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceTxtServiceNotFound) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  EXPECT_FALSE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddServiceTxtUpdate) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/api"));  // Update
  mdns.end();
}

TEST_F(TinyMDNSTest, AddMultipleTxtRecords) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "version", "1.0"));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "api", "rest"));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "charset", "utf-8"));
  mdns.end();
}

TEST_F(TinyMDNSTest, AddTxtForMultipleServices) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  mdns.addService("ssh", "tcp", 22);
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  EXPECT_TRUE(mdns.addServiceTxt("ssh", "tcp", "version", "2.0"));
  mdns.end();
}

// ========================================================================
// Query Result Accessor Tests
// ========================================================================

TEST_F(TinyMDNSTest, HostnameInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  String result = mdns.hostname(-1);
  EXPECT_EQ(result.length(), 0);
}

TEST_F(TinyMDNSTest, InstanceNameInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  String result = mdns.instanceName(999);
  EXPECT_EQ(result.length(), 0);
}

TEST_F(TinyMDNSTest, IPInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  IPAddress result = mdns.IP(0);
  EXPECT_EQ((uint32_t)result, 0);
}

TEST_F(TinyMDNSTest, PortInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  uint16_t result = mdns.port(100);
  EXPECT_EQ(result, 0);
}

TEST_F(TinyMDNSTest, NumTxtInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  int result = mdns.numTxt(-1);
  EXPECT_EQ(result, 0);
}

TEST_F(TinyMDNSTest, TxtKeyInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  String result = mdns.txtKey(0, 0);
  EXPECT_EQ(result.length(), 0);
}

TEST_F(TinyMDNSTest, TxtValueInvalidIndex) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  String result = mdns.txtValue(999, 0);
  EXPECT_EQ(result.length(), 0);
}

TEST_F(TinyMDNSTest, TxtNullKey) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  String result = mdns.txt(0, nullptr);
  EXPECT_EQ(result.length(), 0);
}

// ========================================================================
// Update Method Tests
// ========================================================================

TEST_F(TinyMDNSTest, UpdateNotRunning) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.update();  // Should not crash when not running
}

TEST_F(TinyMDNSTest, UpdateRunning) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.update();  // Should not crash
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, UpdateMultipleTimes) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  mdns.begin("device");
  mdns.addService("http", "tcp", 80);
  
  for (int i = 0; i < 10; i++) {
    mdns.update();
    delay(10);
  }
  
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

// ========================================================================
// Complex Scenario Tests
// ========================================================================

TEST_F(TinyMDNSTest, ComplexScenarioWebServer) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  
  // Setup web server
  EXPECT_TRUE(mdns.begin("webserver"));
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.addService("https", "tcp", 443));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "version", "1.0"));
  EXPECT_TRUE(mdns.addServiceTxt("https", "tcp", "version", "1.0"));
  
  // Simulate network activity
  for (int i = 0; i < 5; i++) {
    mdns.update();
    delay(10);
  }
  
  EXPECT_TRUE(mdns.isRunning());
  mdns.end();
}

TEST_F(TinyMDNSTest, ComplexScenarioMultiService) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  
  // Setup device with multiple services
  EXPECT_TRUE(mdns.begin("multidevice"));
  EXPECT_TRUE(mdns.setInstanceName("My Multi-Service Device"));
  
  // HTTP service
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/web"));
  
  // SSH service
  EXPECT_TRUE(mdns.addService("ssh", "tcp", 22));
  EXPECT_TRUE(mdns.addServiceTxt("ssh", "tcp", "version", "2.0"));
  
  // MQTT service
  EXPECT_TRUE(mdns.addService("mqtt", "tcp", 1883));
  EXPECT_TRUE(mdns.addServiceTxt("mqtt", "tcp", "version", "3.1.1"));
  
  // Simulate network activity
  for (int i = 0; i < 10; i++) {
    mdns.update();
    delay(5);
  }
  
  EXPECT_TRUE(mdns.isRunning());
  
  // Modify services
  EXPECT_TRUE(mdns.setHostname("updated-multidevice"));
  EXPECT_TRUE(mdns.removeService("ssh", "tcp"));
  
  mdns.end();
}

TEST_F(TinyMDNSTest, ComplexScenarioServiceLifecycle) {
  WiFiUDP udp;
  IPAddress test_ip(192, 168, 1, 50);
  TinyMDNS mdns(udp, test_ip);
  
  EXPECT_TRUE(mdns.begin("lifecycle-test"));
  
  // Add services over time
  EXPECT_TRUE(mdns.addService("http", "tcp", 80));
  mdns.update();
  delay(10);
  
  EXPECT_TRUE(mdns.addService("ssh", "tcp", 22));
  mdns.update();
  delay(10);
  
  // Add TXT records
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/"));
  mdns.update();
  delay(10);
  
  // Update services
  EXPECT_TRUE(mdns.addServiceTxt("http", "tcp", "path", "/api"));
  mdns.update();
  delay(10);
  
  // Remove service
  EXPECT_TRUE(mdns.removeService("ssh", "tcp"));
  mdns.update();
  delay(10);
  
  mdns.end();
  EXPECT_FALSE(mdns.isRunning());
}
