# TinyMDNS

Header-only mDNS / DNS-SD responder and resolver for Arduino.

- **Portable**: Works with any Arduino UDP implementation (WiFiUDP, EthernetUDP, Arduino Emulator, ...).
- **No magic**: Requires explicit UDP and IP injection—no WiFi auto-detection or global objects.
- **Header-only**: Everything in `src/TinyMDNS.h`, no compilation required.
- **CMake support**: Includes build system for the Arduino Emulator.

## Why another mDNS library?

At first glance, another mDNS library for Arduino might seem unnecessary. The ESP32 platform already provides a built-in mDNS implementation, so why introduce an additional library?

The answer is __platform independence__.

The existing mDNS implementations are typically tied to a specific networking stack or hardware platform. For example, the ESP32 provides its own mDNS implementation, but this functionality is not necessarily available on other Arduino platforms.

This library takes a different approach: instead of relying on platform-specific mDNS implementations, it provides a portable implementation that can run across different Arduino environment

## Usage

```cpp
#include <TinyMDNS.h>

// Create UDP and responder with injected UDP and IP
WiFiUDP udp;
TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));

void setup() {
  mdns.begin("esp32");  // start with hostname, optional TTL
  mdns.addService("http", "tcp", 80);
  mdns.addServiceTxt("http", "tcp", "path", "/");
}

void loop() {
  mdns.update();  // must be called regularly
}
```

## Supported API

**Server (responding):**
`TinyMDNS(udp, ip)` (constructor), `begin(hostname, ttl)`, `end()`, `setHostname()`, `setInstanceName()`,
`addService(svc, proto, port)`, `addService(instance, svc, proto, port)`,
`addServiceTxt()`, `removeService()`, `update()`, `isRunning()`.

**Client (querying):**
`queryService(svc, proto, timeout)`, `hostname(i)`, `IP(i)`, `port(i)`,
`instanceName(i)`, `numTxt(i)`, `txtKey()`, `txtValue()`, `txt()`, `queryHost(host, timeout)`.

**Limitations:** no conflict probing, no IPv6, instance names must not contain dots.

## CMake / Arduino Emulator

```sh
cmake -S . -B build -DTINYMDNS_USE_ARDUINO_EMULATOR=ON -DTINYMDNS_BUILD_EXAMPLES=ON
cmake --build build
```

The `TinyMDNS` interface target exposes `src/` as include directory. The emulator is fetched with
`FetchContent`; override `TINYMDNS_EMULATOR_GIT_REPOSITORY`, `TINYMDNS_EMULATOR_GIT_TAG` and
`TINYMDNS_EMULATOR_TARGET` if needed. Link your own targets with `target_link_libraries(my_app PRIVATE TinyMDNS)`.
