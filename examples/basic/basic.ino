#include <Arduino.h>
#include <TinyMDNS.h>

// UDP implementation (WiFiUDP, EthernetUDP, or Arduino Emulator's default)
WiFiUDP udp;

// Create mDNS service with injected UDP and IP address
TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));

void setup() {
  Serial.begin(115200);
  delay(100);
  
  // Start mDNS service with hostname
  if (!mdns.begin("esp32", 120)) {
    Serial.println("Error starting mDNS");
    return;
  }
  
  // Add services
  mdns.addService("http", "tcp", 80);
  mdns.addServiceTxt("http", "tcp", "path", "/");
  mdns.addServiceTxt("http", "tcp", "version", "1.0");
  
  Serial.println("mDNS service started: esp32.local");
  Serial.println("Service: _http._tcp.local:80");
}

void loop() {
  mdns.update();
  delay(10);
}
