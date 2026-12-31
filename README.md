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

This library takes a different approach: instead of relying on platform-specific mDNS implementations, it provides a portable implementation that can run across different Arduino environments.

## Documentation

- [Wiki](https://github.com/pschatzmann/TinyMDNS/wiki)
  - [Server](https://github.com/pschatzmann/TinyMDNS/wiki/Server): announce your device and its services
  - [Client](https://github.com/pschatzmann/TinyMDNS/wiki/Client): find services and resolve host names
- [Class Documentation](https://pschatzmann.github.io/TinyMDNS/classtinymdns_1_1TinyMDNS.html)
- [Example](examples/basic/basic.ino)

## Installation in Arduino

You can download the library as zip and call Sketch -> Include Library -> Add .ZIP Library. Or you can git clone this project into the Arduino libraries folder, e.g. with

```sh
cd ~/Documents/Arduino/libraries
git clone https://github.com/pschatzmann/TinyMDNS.git
```

I recommend to use git because you can easily update to the latest version just by executing the `git pull` command in the project folder.
