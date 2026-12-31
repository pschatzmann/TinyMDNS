#pragma once

/**
 * @file TinyMDNS.h
 * @brief Header-only mDNS / DNS-SD responder and resolver for Arduino.
 * 
 * A portable, dependency-free implementation that works with any Arduino UDP stack:
 * WiFiUDP, EthernetUDP, or the Arduino Emulator.
 *
 * Usage: inject UDP and IP address via constructor (or setIP()), then call begin() with hostname:
 * @code
 *   WiFiUDP udp;
 *   TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));
 *   mdns.begin("hostname");
 *   mdns.addService("http", "tcp", 80);
 *   
 *   void loop() {
 *     mdns.update();  // must be called regularly
 *   }
 * @endcode
 *
 * Configuration macros (define before including):
 * - TINY_MDNS_MAX_PACKET: size of the send/receive buffers (default 512)
 *
 * @author Arduino Community
 * @version 1.0.0
 */

#include <Arduino.h>
#include <IPAddress.h>
#include <Udp.h>
#include <string.h>
#include <vector>

#ifndef TINY_MDNS_MAX_PACKET
#define TINY_MDNS_MAX_PACKET 512
#endif

namespace tinymdns {

constexpr uint16_t MDNS_PORT = 5353;
constexpr uint16_t TYPE_A = 1;
constexpr uint16_t TYPE_PTR = 12;
constexpr uint16_t TYPE_TXT = 16;
constexpr uint16_t TYPE_SRV = 33;
constexpr uint16_t TYPE_ANY = 255;
constexpr uint16_t CLASS_IN = 1;
constexpr uint16_t CACHE_FLUSH = 0x8000;

/**
 * @class TinyMDNS
 * @brief mDNS service responder and resolver for Arduino networks.
 *
 * Provides both server (responding to queries) and client (querying services) functionality.
 * Requires explicit UDP injection via constructor and the IP address via constructor or setIP().
 * 
 * @note Thread-safety: Not thread-safe. Call all methods from the same thread/context.
 * @note Memory: Uses stack-allocated buffers for DNS packets (configurable via TINY_MDNS_MAX_PACKET).
 */
class TinyMDNS {
 public:
  /**
   * @struct TxtEntry
   * @brief A key-value pair for mDNS TXT records.
   */
  struct TxtEntry {
    String key;    ///< TXT record key
    String value;  ///< TXT record value
  };

  /**
   * @struct QueryResult
   * @brief Result of a service or host query.
   * 
   * Contains all information about a discovered service or host,
   * including instance name, hostname, IP address, port, and TXT records.
   */
  struct QueryResult {
    String instance;              ///< Instance name (e.g., "My Printer")
    String hostname;              ///< Hostname (e.g., "printer")
    IPAddress ip;                 ///< IPv4 address
    uint16_t port = 0;            ///< Service port
    std::vector<TxtEntry> txt;    ///< TXT records
  };

  /**
   * @brief Constructor: inject UDP and IP address.
   * 
   * Creates a new MDNSResponder with the given UDP implementation and IP address.
   * Both must remain valid for the lifetime of the responder.
   *
   * @param[in] udp Reference to a UDP object (must be initialized and remain valid).
   *                Must support beginMulticast(), parsePacket(), remoteIP(), remotePort(),
   *                read(), write(), beginPacket(), endPacket(), stop(), and available().
   * @param[in] ip Device IP address (0.0.0.0 is invalid and will disable the responder).
   *
   * @note The UDP object must outlive the MDNSResponder. Call begin() to activate.
   * @note If ip is 0.0.0.0, the responder is marked as invalid and begin() will fail.
   *
   * @example
   * @code
   *   WiFiUDP udp;
   *   TinyMDNS mdns(udp, IPAddress(192, 168, 1, 50));
   * @endcode
   */
  TinyMDNS(UDP& udp, IPAddress ip) : _udpRef(&udp), _udp(&udp), _ip(ip) {
    if ((uint32_t)ip == 0) {
      _udp = nullptr;  // mark as invalid if IP is 0.0.0.0
    }
  }

  /**
   * @brief Constructor without IP address: define it with setIP() before begin().
   *
   * Use this for global objects, when the address is only known after the
   * network has been started (e.g. with DHCP).
   *
   * @param[in] udp Reference to a UDP object: see the other constructor.
   *
   * @code
   *   WiFiUDP udp;
   *   TinyMDNS mdns(udp);
   *
   *   void setup() {
   *     // ... connect to the network
   *     mdns.setIP(WiFi.localIP());
   *     mdns.begin("esp32");
   *   }
   * @endcode
   */
  explicit TinyMDNS(UDP& udp) : TinyMDNS(udp, IPAddress(0, 0, 0, 0)) {}

  /**
   * @brief Define or change the IP address which is announced.
   *
   * If the responder is running, the new address is announced immediately. Call
   * begin() again if the network interface was restarted: the services are kept.
   *
   * @param[in] ip Device IP address.
   * @return false if ip is 0.0.0.0: the current address is not changed.
   */
  bool setIP(IPAddress ip) {
    if ((uint32_t)ip == 0) return false;
    if (ip == _ip) return true;
    _ip = ip;
    if (_running) scheduleAnnounce();
    return true;
  }

  // ---------------------------------------------------------------- lifecycle

  /**
   * @brief Start the mDNS responder with the given hostname.
   * 
   * Begins listening for multicast DNS queries on the mDNS port (5353) and
   * sends announcements of this device's services.
   * 
   * @param[in] hostname Device name (e.g., "esp32"). Will be published as "hostname.local".
   *                     Must not be NULL or empty. Underscores are allowed.
   * @param[in] ttl Time-to-live for mDNS records in seconds. Default is 120.
   *
   * @return true if the responder was successfully started, false otherwise.
   * @retval false no valid IP address was defined in the constructor or with setIP()
   * @retval false hostname is NULL or empty
   * @retval false UDP multicast binding failed (beginMulticast() returned false)
   *
   * @note Must be called before update() or any service-related methods.
   * @note The hostname is converted to lowercase and ".local" suffix is stripped if present.
   *
   * @see end(), setHostname(), update()
   */
  bool begin(const char* hostname, uint32_t ttl = 120) {
    end();
    // Restore the UDP pointer from the original reference
    if (_udpRef != nullptr) {
      _udp = _udpRef;
    }
    if (_udp == nullptr || (uint32_t)_ip == 0) return false;
    if (hostname == nullptr || *hostname == 0) return false;
    _hostname = stripLocal(hostname);
    _instanceName = _hostname;
    _ttl = ttl;
    if (!_udp->beginMulticast(group(), MDNS_PORT)) {
      return false;
    }
    _running = true;
    scheduleAnnounce();
    return true;
  }

  /**
   * @brief Stop the mDNS responder.
   * 
   * Stops listening for multicast DNS queries and clears all scheduled announcements.
   * If running, a goodbye (records with TTL 0) is sent first, so that other devices
   * discard the hostname and the services. The network must still be connected for this.
   * The responder can be restarted by calling begin() again.
   * 
   * @note Safe to call even if begin() was not called or failed.
   * @note Does not clear registered services; they persist for the next begin() call.
   *
   * @see begin()
   */
  void end() {
    if (_running) {
      for (size_t i = 0; i < _services.size(); i++) sendGoodbye(i);
      sendHostGoodbye();
    }
    if (_udp != nullptr) {
      _udp->stop();
      _udp = nullptr;
    }
    _running = false;
    _announcesLeft = 0;
  }

  /**
   * @brief Check if the responder is currently active.
   * 
   * @return true if begin() was called successfully and end() has not been called,
   *         false otherwise.
   *
   * @see begin(), end()
   */
  bool isRunning() const { return _running; }

  /**
   * @brief Set a new hostname for this device.
   * 
   * Changes the device hostname and publishes the update. If the instance name
   * was automatically derived from the old hostname, it is also updated.
   * 
   * @param[in] hostname New device name (e.g., "esp32-bedroom").
   *                      Must not be NULL or empty.
   *
   * @return true if the hostname was successfully set, false otherwise.
   * @retval false hostname is NULL or empty
   *
   * @note If running, an announcement is scheduled. Changes take effect within 1-3 seconds.
   * @note The ".local" suffix is automatically stripped if present.
   *
   * @see setInstanceName()
   */
  bool setHostname(const char* hostname) {
    if (hostname == nullptr || *hostname == 0) return false;
    String name = stripLocal(hostname);
    // keep the instance name in sync if it was derived from the old hostname
    if (_instanceName.equalsIgnoreCase(_hostname)) changeInstanceName(name);
    if (_running && !name.equalsIgnoreCase(_hostname)) sendHostGoodbye();
    _hostname = name;
    if (_running) scheduleAnnounce();
    return true;
  }

  /**
   * @brief Set a custom instance name for the device.
   * 
   * The instance name is used to identify this specific device among others providing
   * the same services. For example, "My Printer" for a printer service.
   * 
   * @param[in] name Custom instance name. If empty or NULL, defaults to the hostname.
   *                  Must not contain dots.
   *
   * @return true if the instance name was successfully set, false otherwise.
   * @retval false name is NULL or empty
   *
   * @note If running, an announcement is scheduled. Changes take effect within 1-3 seconds.
   *
   * @see setHostname()
   */
  bool setInstanceName(const char* name) {
    if (name == nullptr || *name == 0) return false;
    changeInstanceName(name);
    if (_running) scheduleAnnounce();
    return true;
  }

  // ----------------------------------------------------------------- services

  /**
   * @brief Register a service offered by this device.
   * 
   * Makes a service (e.g., HTTP web server) discoverable via mDNS queries.
   * Uses the device's instance name as the service instance name.
   *
   * @param[in] service Service name without underscore (e.g., "http", "ssh", "telnet").
   * @param[in] proto Protocol without underscore (e.g., "tcp", "udp").
   * @param[in] port Service port number (1-65535). Must not be 0.
   *
   * @return true if the service was successfully registered, false otherwise.
   * @retval false service, proto are NULL, or port is 0
   *
   * @note If a service with the same name and protocol already exists, it is updated.
   * @note If running, an announcement is scheduled.
   * @note Underscores in service and proto are automatically stripped.
   *
   * @example
   * @code
   *   mdns.addService("http", "tcp", 80);  // HTTP web server on port 80
   *   mdns.addService("ssh", "tcp", 22);   // SSH server on port 22
   * @endcode
   *
   * @see addService(const char*, const char*, const char*, uint16_t), 
   *      addServiceTxt(), removeService()
   */
  bool addService(const char* service, const char* proto, uint16_t port) {
    return addService("", service, proto, port);
  }

  /**
   * @brief Register a service with a custom instance name.
   * 
   * Makes a service discoverable via mDNS with a user-defined instance name.
   * This allows multiple instances of the same service with different names.
   *
   * @param[in] instance Custom instance name (e.g., "My Printer", "Kitchen Display").
   *                     If empty, the device's instance name is used.
   *                     Must not contain dots.
   * @param[in] service Service name without underscore (e.g., "http", "ipp", "ssh").
   * @param[in] proto Protocol without underscore (e.g., "tcp", "udp").
   * @param[in] port Service port number (1-65535). Must not be 0.
   *
   * @return true if the service was successfully registered, false otherwise.
   * @retval false service, proto are NULL, or port is 0
   *
   * @note If a service with the same name and protocol already exists, it is updated.
   * @note If running, an announcement is scheduled.
   *
   * @example
   * @code
   *   mdns.addService("My Printer", "ipp", "tcp", 631);  // IPP printer
   * @endcode
   *
   * @see addService(const char*, const char*, uint16_t), 
   *      addServiceTxt(), removeService()
   */
  bool addService(const char* instance, const char* service, const char* proto, uint16_t port) {
    if (service == nullptr || proto == nullptr || port == 0) return false;
    Service* existing = findService(service, proto);
    if (existing != nullptr) {
      String name(instance ? instance : "");
      // the old instance name is not valid any more
      if (_running && !instOf(*existing).equalsIgnoreCase(name.length() ? name : _instanceName))
        sendGoodbye(existing - _services.data());
      existing->instance = name;
      existing->port = port;
    } else {
      Service s;
      s.instance = instance ? instance : "";
      s.service = stripUnderscore(service);
      s.proto = stripUnderscore(proto);
      s.port = port;
      _services.push_back(s);
    }
    if (_running) scheduleAnnounce();
    return true;
  }

  /**
   * @brief Add or update a TXT record for a registered service.
   * 
   * TXT records provide additional metadata about a service, such as version,
   * capabilities, or configuration parameters.
   *
   * @param[in] service Service name without underscore (e.g., "http").
   * @param[in] proto Protocol without underscore (e.g., "tcp").
   * @param[in] key TXT record key (e.g., "path", "version", "api").
   *                Must not be NULL.
   * @param[in] value TXT record value (e.g., "/", "1.0", "rest").
   *                  If NULL, an empty value is used.
   *
   * @return true if the TXT record was successfully added or updated, false otherwise.
   * @retval false service not found, or key is NULL
   *
   * @note If a TXT record with the same key already exists, its value is updated.
   * @note If running, an announcement is scheduled. Changes take effect within 1-3 seconds.
   * @note TXT record values can be up to 255 characters.
   *
   * @example
   * @code
   *   mdns.addServiceTxt("http", "tcp", "path", "/web");
   *   mdns.addServiceTxt("http", "tcp", "version", "1.0");
   * @endcode
   *
   * @see addService(), removeService()
   */
  bool addServiceTxt(const char* service, const char* proto, const char* key, const char* value) {
    Service* s = findService(service, proto);
    if (s == nullptr || key == nullptr) return false;
    const char* v = value ? value : "";
    for (auto& t : s->txt) {
      if (t.key.equals(key)) {
        t.value = v;
        if (_running) scheduleAnnounce();
        return true;
      }
    }
    TxtEntry t;
    t.key = key;
    t.value = v;
    s->txt.push_back(t);
    if (_running) scheduleAnnounce();
    return true;
  }

  /**
   * @brief Add a subtype to a registered service (RFC 6763, section 7.1).
   *
   * Clients can then find the service with the more specific name
   * "_subtype._sub._service._proto.local", in addition to the regular one.
   *
   * @param[in] service Service name without underscore (e.g., "ipp").
   * @param[in] proto Protocol without underscore (e.g., "tcp").
   * @param[in] subtype Subtype without underscore (e.g., "universal").
   *
   * @return true if the subtype is registered, also if it existed already.
   * @retval false service not found: call addService() first
   * @retval false subtype is NULL, empty, contains a dot or is too long
   *
   * @code
   *   mdns.addService("ipp", "tcp", 631);
   *   mdns.addServiceSubtype("ipp", "tcp", "universal");  // needed for AirPrint
   * @endcode
   *
   * @see addService(), removeService()
   */
  bool addServiceSubtype(const char* service, const char* proto, const char* subtype) {
    Service* s = findService(service, proto);
    if (s == nullptr) return false;
    String sub = stripUnderscore(subtype);
    // a label has max 63 characters including the underscore
    if (sub.length() == 0 || sub.length() > 62 || sub.indexOf('.') >= 0) return false;
    for (auto& existing : s->subtypes)
      if (existing.equalsIgnoreCase(sub)) return true;
    s->subtypes.push_back(sub);
    if (_running) scheduleAnnounce();
    return true;
  }

  /**
   * @brief Remove a previously registered service.
   * 
   * @param[in] service Service name without underscore (e.g., "http").
   * @param[in] proto Protocol without underscore (e.g., "tcp").
   *
   * @return true if the service was found and removed, false otherwise.
   * @retval false service not found
   *
   * @note If running, a goodbye is sent immediately: the records of the service with a
   *       TTL of 0, which tells other devices to discard it.
   *
   * @see addService()
   */
  bool removeService(const char* service, const char* proto) {
    String s = stripUnderscore(service);
    String p = stripUnderscore(proto);
    for (auto it = _services.begin(); it != _services.end(); ++it) {
      if (it->service.equalsIgnoreCase(s) && it->proto.equalsIgnoreCase(p)) {
        if (_running) sendGoodbye(it - _services.begin());
        _services.erase(it);
        return true;
      }
    }
    return false;
  }

  // ------------------------------------------------------------------ process

  /**
   * @brief Process mDNS packets and send announcements.
   * 
   * Must be called regularly (e.g., in the Arduino loop()) to:
   * - Receive and answer incoming mDNS queries
   * - Send periodic service announcements
   * - Handle state machine for multi-part announcements
   * 
   * This is a non-blocking call that processes up to 4 incoming packets per call.
   * Service announcements are sent in 3 waves at 1-second intervals.
   *
   * @note If not running (begin() was not called or failed), this method does nothing.
   * @note Should be called at least once every 100 milliseconds for timely query responses.
   * @note Typical Arduino loop: call update() 10+ times per second for best responsiveness.
   *
   * @example
   * @code
   *   void loop() {
   *     mdns.update();
   *     // ... other loop code ...
   *     delay(10);  // 100 updates per second
   *   }
   * @endcode
   *
   * @see begin(), end()
   */
  void update() {
    if (!_running) return;
    for (int i = 0; i < 4; i++) {
      IPAddress from;
      uint16_t port = 0;
      int n = receivePacket(from, port);
      if (n <= 0) break;
      if (n >= 12 && (rd16(_in + 2) & 0x8000)) {
        // a response: kept for the query of startQueryService() (also the announcement of a device
        // that has just started), read by pollQueryService()
        if (_queryType.length()) mergeRecords(_in, n, _queryRecs);
        continue;
      }
      handleQuery(_in, n, from, port);
    }
    if (_announcesLeft > 0 && (long)(millis() - _nextAnnounce) >= 0) {
      announce();
    }
  }

  // ------------------------------------------------------------------ queries

  /**
   * @brief Query for instances of a specific service.
   * 
   * Sends an mDNS query for all instances of a service and waits for responses.
   * Results are stored internally and can be accessed via hostname(), IP(), port(),
   * instanceName(), numTxt(), txtKey(), txtValue(), and txt() methods.
   *
   * @param[in] service Service name without underscore (e.g., "http", "ssh", "_http" also accepted).
   * @param[in] proto Protocol without underscore (e.g., "tcp", "udp", "_tcp" also accepted).
   * @param[in] timeout Query timeout in milliseconds. Default is 3000 (3 seconds).
   *
   * @return Number of instances found (0 or more).
   * @retval 0 No instances found, or UDP is not initialized.
   *
   * @note Blocks until timeout expires. Processes both query responses and incoming queries.
   * @note Results are stored in an internal vector. The vector is cleared before each query.
   * @note Underscores in service and proto are automatically stripped.
   * @note Typical timeout: 3000-5000 ms on fast networks, 5000+ ms on slower networks.
   *
   * @example
   * @code
   *   int found = mdns.queryService("http", "tcp");
   *   for (int i = 0; i < found; i++) {
   *     Serial.print(mdns.hostname(i));
   *     Serial.print(":");
   *     Serial.println(mdns.port(i));
   *   }
   * @endcode
   *
   * @see hostname(), IP(), port(), instanceName(), numTxt(), txt(), queryHost()
   */
  int queryService(const char* service, const char* proto, uint32_t timeout = 3000) {
    stopQueryService();  // the answers of this query only
    _results.clear();
    if (!startQueryService(service, proto)) return 0;
    return pollQueryService(timeout);
  }

  /**
   * @brief Sends a query for the instances of a service without waiting for the answers.
   *
   * The non-blocking form of queryService(): call pollQueryService() from the loop to collect the
   * answers as they arrive. Calling it again sends the query again and keeps the answers collected
   * so far (a repeated query on a lossy network).
   *
   * @param[in] service Service name without underscore (e.g., "http").
   * @param[in] proto Protocol without underscore (e.g., "tcp").
   * @return true if the query was sent.
   *
   * @see pollQueryService(), stopQueryService(), queryService()
   */
  bool startQueryService(const char* service, const char* proto) {
    if (_udp == nullptr) return false;
    String st = svcType(stripUnderscore(service), stripUnderscore(proto));
    if (!st.equalsIgnoreCase(_queryType)) {
      _queryType = st;
      _queryRecs.clear();
      _results.clear();
    }
    return sendQuery(st.c_str(), TYPE_PTR);
  }

  /**
   * @brief Collects the answers to startQueryService() that have arrived.
   *
   * Reads the packets waiting now (timeout 0) or for up to timeout ms, and rebuilds the results
   * (hostname(), IP(), port(), ...). Incoming queries are answered meanwhile.
   *
   * @param[in] timeout Milliseconds to wait for packets; 0 reads only what is there.
   * @return Number of instances found so far.
   */
  int pollQueryService(uint32_t timeout = 0) {
    if (_udp == nullptr || _queryType.length() == 0) return 0;
    collect(timeout, _queryRecs);
    _results.clear();
    for (auto& p : _queryRecs) {
      if (p.type != TYPE_PTR || !p.name.equalsIgnoreCase(_queryType)) continue;
      if (findResult(p.target) >= 0) continue;
      QueryResult res;
      res.instance = p.target;
      for (auto& s : _queryRecs) {
        if (s.type == TYPE_SRV && s.name.equalsIgnoreCase(p.target)) {
          res.port = s.port;
          res.hostname = s.target;
          break;
        }
      }
      for (auto& t : _queryRecs) {
        if (t.type == TYPE_TXT && t.name.equalsIgnoreCase(p.target)) {
          res.txt = t.txt;
          break;
        }
      }
      for (auto& a : _queryRecs) {
        if (a.type == TYPE_A && a.name.equalsIgnoreCase(res.hostname)) {
          res.ip = a.ip;
          break;
        }
      }
      _results.push_back(res);
    }
    return (int)_results.size();
  }

  /// Ends the query of startQueryService(): the next one starts with no answers
  void stopQueryService() {
    _queryType = "";
    _queryRecs.clear();
  }

  /**
   * @brief Get the hostname of a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @return Hostname without ".local" suffix. Returns empty string if index is invalid.
   *
   * @see queryService(), instanceName()
   */
  String hostname(int idx) const { return valid(idx) ? stripLocal(_results[idx].hostname.c_str()) : String(); }

  /**
   * @brief Get the instance name of a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @return Instance name. Returns empty string if index is invalid.
   *
   * @see queryService(), hostname()
   */
  String instanceName(int idx) const { return valid(idx) ? _results[idx].instance : String(); }

  /**
   * @brief Get the IPv4 address of a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @return IPv4 address. Returns 0.0.0.0 if index is invalid or address not found.
   *
   * @see queryService(), hostname(), port()
   */
  IPAddress IP(int idx) const { return valid(idx) ? _results[idx].ip : IPAddress(); }

  /**
   * @brief Get the port number of a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @return Port number (1-65535). Returns 0 if index is invalid or port not found.
   *
   * @see queryService(), IP()
   */
  uint16_t port(int idx) const { return valid(idx) ? _results[idx].port : 0; }

  /**
   * @brief Get the number of TXT records for a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @return Number of TXT records (0 or more). Returns 0 if index is invalid.
   *
   * @see queryService(), txtKey(), txtValue(), txt()
   */
  int numTxt(int idx) const { return valid(idx) ? (int)_results[idx].txt.size() : 0; }

  /**
   * @brief Get the key of a TXT record from a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @param[in] i TXT record index (0 to numTxt(idx)-1).
   * @return TXT record key. Returns empty string if indices are invalid.
   *
   * @see queryService(), numTxt(), txtValue(), txt()
   */
  String txtKey(int idx, int i) const {
    return (valid(idx) && i >= 0 && (size_t)i < _results[idx].txt.size()) ? _results[idx].txt[i].key : String();
  }

  /**
   * @brief Get the value of a TXT record from a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @param[in] i TXT record index (0 to numTxt(idx)-1).
   * @return TXT record value. Returns empty string if indices are invalid.
   *
   * @see queryService(), numTxt(), txtKey(), txt()
   */
  String txtValue(int idx, int i) const {
    return (valid(idx) && i >= 0 && (size_t)i < _results[idx].txt.size()) ? _results[idx].txt[i].value : String();
  }

  /**
   * @brief Get a TXT record value by key from a query result.
   * 
   * @param[in] idx Result index (0 to queryService()-1).
   * @param[in] key TXT record key (e.g., "path", "version").
   * @return TXT record value. Returns empty string if key not found or index is invalid.
   *
   * @example
   * @code
   *   String path = mdns.txt(0, "path");  // e.g., returns "/web"
   * @endcode
   *
   * @see queryService(), txtKey(), txtValue()
   */
  String txt(int idx, const char* key) const {
    if (!valid(idx) || key == nullptr) return String();
    for (auto& t : _results[idx].txt)
      if (t.key.equals(key)) return t.value;
    return String();
  }

  /**
   * @brief Query for the IPv4 address of a hostname.
   * 
   * Sends an mDNS query for A records and waits for responses.
   * This is useful for resolving device hostnames to IP addresses.
   *
   * @param[in] host Hostname to resolve (e.g., "printer", "esp32" or "printer.local").
   *                 ".local" suffix is automatically added if not present.
   * @param[in] timeout Query timeout in milliseconds. Default is 3000 (3 seconds).
   *
   * @return Resolved IPv4 address. Returns 0.0.0.0 if not found or UDP is not initialized.
   *
   * @note Blocks until timeout expires.
   * @note The ".local" suffix is automatically appended if not present.
   *
   * @example
   * @code
   *   IPAddress ip = mdns.queryHost("printer");
   *   if (ip != IPAddress(0, 0, 0, 0)) {
   *     Serial.println(ip);  // Print resolved address
   *   }
   * @endcode
   *
   * @see queryService()
   */
  IPAddress queryHost(const char* host, uint32_t timeout = 3000) {
    if (_udp == nullptr || host == nullptr) return IPAddress();
    String fq = stripLocal(host) + ".local";
    sendQuery(fq.c_str(), TYPE_A);
    std::vector<Rec> recs;
    collect(timeout, recs);
    for (auto& r : recs) {
      if (r.type == TYPE_A && r.name.equalsIgnoreCase(fq)) return r.ip;
    }
    return IPAddress();
  }

 private:
  enum Kind : uint8_t { KIND_A, KIND_PTR, KIND_SRV, KIND_TXT, KIND_SUBTYPE };

  struct Service {
    String instance;  // empty = use instance name of the responder
    String service;   // without underscore, e.g. "http"
    String proto;     // without underscore, e.g. "tcp"
    uint16_t port = 0;
    std::vector<TxtEntry> txt;
    std::vector<String> subtypes;  // without underscore, e.g. "universal"
  };

  struct OutRec {
    uint8_t kind;
    size_t svc;
    size_t sub;  // index of the subtype for KIND_SUBTYPE
  };

  struct Rec {
    String name;
    uint16_t type = 0;
    uint32_t ttl = 0;
    String target;
    uint16_t port = 0;
    IPAddress ip;
    std::vector<TxtEntry> txt;
  };

  struct Writer {
    uint8_t* buf;
    size_t cap;
    size_t pos;
    Writer(uint8_t* b, size_t c) : buf(b), cap(c), pos(0) {}
    void u8(uint8_t v) {
      if (pos < cap) buf[pos] = v;
      pos++;
    }
    void u16(uint16_t v) {
      u8(v >> 8);
      u8(v & 0xFF);
    }
    void u32(uint32_t v) {
      u16(v >> 16);
      u16(v & 0xFFFF);
    }
    void bytes(const uint8_t* p, size_t n) {
      for (size_t i = 0; i < n; i++) u8(p[i]);
    }
    void name(const char* n) {
      while (*n) {
        const char* dot = strchr(n, '.');
        size_t len = dot ? (size_t)(dot - n) : strlen(n);
        if (len > 0 && len <= 63) {
          u8((uint8_t)len);
          bytes((const uint8_t*)n, len);
        }
        if (dot == nullptr) break;
        n = dot + 1;
      }
      u8(0);
    }
    bool overflow() const { return pos > cap; }
  };

  // ------------------------------------------------------------ helpers

  static IPAddress group() { return IPAddress(224, 0, 0, 251); }

  static String stripUnderscore(const char* s) {
    String r(s ? s : "");
    if (r.startsWith("_")) r.remove(0, 1);
    return r;
  }

  static String stripLocal(const char* s) {
    String r(s ? s : "");
    if (r.endsWith(".local")) r.remove(r.length() - 6);
    return r;
  }

  static String svcType(const String& svc, const String& proto) {
    return "_" + svc + "._" + proto + ".local";
  }

  static uint16_t rd16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }

  static void pushUnique(std::vector<OutRec>& v, uint8_t kind, size_t svc, size_t sub = 0) {
    for (auto& x : v)
      if (x.kind == kind && x.svc == svc && x.sub == sub) return;
    OutRec r;
    r.kind = kind;
    r.svc = svc;
    r.sub = sub;
    v.push_back(r);
  }

  bool valid(int idx) const { return idx >= 0 && (size_t)idx < _results.size(); }

  int findResult(const String& instance) const {
    for (size_t i = 0; i < _results.size(); i++)
      if (_results[i].instance.equalsIgnoreCase(instance)) return (int)i;
    return -1;
  }

  String hostFQDN() const { return _hostname + ".local"; }

  String instOf(const Service& s) const { return s.instance.length() ? s.instance : _instanceName; }

  String instFQDN(const Service& s) const { return instOf(s) + "." + svcType(s.service, s.proto); }

  // e.g. _universal._sub._ipp._tcp.local
  String subFQDN(const Service& s, size_t sub) const {
    return "_" + s.subtypes[sub] + "._sub." + svcType(s.service, s.proto);
  }

  IPAddress localIP() const { return _ip; }

  bool hasLocalIP() const { return (uint32_t)_ip != 0; }

  Service* findService(const char* service, const char* proto) {
    String s = stripUnderscore(service);
    String p = stripUnderscore(proto);
    for (auto& sv : _services)
      if (sv.service.equalsIgnoreCase(s) && sv.proto.equalsIgnoreCase(p)) return &sv;
    return nullptr;
  }

  void scheduleAnnounce() {
    _announcesLeft = 3;
    _nextAnnounce = millis();
  }

  // Reads a (possibly compressed) DNS name starting at off
  static bool readName(const uint8_t* msg, size_t len, size_t& off, String& out) {
    out = "";
    size_t p = off;
    size_t end = 0;
    bool jumped = false;
    int hops = 0;
    while (true) {
      if (p >= len) return false;
      uint8_t l = msg[p];
      if (l == 0) {
        p++;
        break;
      }
      if ((l & 0xC0) == 0xC0) {
        if (p + 1 >= len) return false;
        if (!jumped) {
          end = p + 2;
          jumped = true;
        }
        p = ((l & 0x3F) << 8) | msg[p + 1];
        if (++hops > 32) return false;
        continue;
      }
      if (p + 1 + l > len) return false;
      if (out.length()) out += '.';
      for (size_t i = 0; i < l; i++) out += (char)msg[p + 1 + i];
      p += 1 + l;
    }
    off = jumped ? end : p;
    return true;
  }

  int receivePacket(IPAddress& from, uint16_t& port) {
    if (_udp == nullptr) return 0;
    int n = _udp->parsePacket();
    if (n <= 0) return 0;
    from = _udp->remoteIP();
    port = _udp->remotePort();
    size_t want = (size_t)n < sizeof(_in) ? (size_t)n : sizeof(_in);
    int got = _udp->read(_in, want);
    while (_udp->available() > 0) _udp->read();  // discard the rest of an oversized packet
    return got > 0 ? got : 0;
  }

  bool sendMessage(const uint8_t* buf, size_t len, IPAddress to, uint16_t port) {
    if (_udp == nullptr) return false;
    _udp->beginPacket(to, port);
    _udp->write(buf, len);
    return _udp->endPacket() != 0;
  }

  void writeRR(Writer& w, const String& name, uint16_t type, uint16_t cls, uint32_t ttl, size_t& lenPos) const {
    w.name(name.c_str());
    w.u16(type);
    w.u16(cls);
    w.u32(ttl);
    lenPos = w.pos;
    w.u16(0);  // rdlength placeholder
  }

  static void patchLen(Writer& w, size_t lenPos) {
    size_t l = w.pos - lenPos - 2;
    if (lenPos + 1 < w.cap) {
      w.buf[lenPos] = (uint8_t)(l >> 8);
      w.buf[lenPos + 1] = (uint8_t)(l & 0xFF);
    }
  }

  void writeRecord(Writer& w, const OutRec& r, bool goodbye) const {
    const uint32_t ttl = goodbye ? 0 : _ttl;
    const uint32_t ptrTtl = goodbye ? 0 : 4500;
    size_t lp = 0;
    if (r.kind == KIND_A) {
      IPAddress ip = localIP();
      writeRR(w, hostFQDN(), TYPE_A, CLASS_IN | CACHE_FLUSH, ttl, lp);
      for (int i = 0; i < 4; i++) w.u8(ip[i]);
      patchLen(w, lp);
      return;
    }
    if (r.svc >= _services.size()) return;
    const Service& s = _services[r.svc];
    switch (r.kind) {
      case KIND_PTR:
        writeRR(w, svcType(s.service, s.proto), TYPE_PTR, CLASS_IN, ptrTtl, lp);
        w.name(instFQDN(s).c_str());
        break;
      case KIND_SUBTYPE:
        if (r.sub >= s.subtypes.size()) return;
        writeRR(w, subFQDN(s, r.sub), TYPE_PTR, CLASS_IN, ptrTtl, lp);
        w.name(instFQDN(s).c_str());
        break;
      case KIND_SRV:
        writeRR(w, instFQDN(s), TYPE_SRV, CLASS_IN | CACHE_FLUSH, ttl, lp);
        w.u16(0);  // priority
        w.u16(0);  // weight
        w.u16(s.port);
        w.name(hostFQDN().c_str());
        break;
      case KIND_TXT:
        writeRR(w, instFQDN(s), TYPE_TXT, CLASS_IN | CACHE_FLUSH, ttl, lp);
        if (s.txt.empty()) {
          w.u8(0);
        } else {
          for (auto& t : s.txt) {
            String e = t.key + "=" + t.value;
            size_t len = e.length() > 255 ? 255 : e.length();
            w.u8((uint8_t)len);
            w.bytes((const uint8_t*)e.c_str(), len);
          }
        }
        break;
      default:
        break;
    }
    patchLen(w, lp);
  }

  bool sendResponse(uint16_t id, const std::vector<OutRec>& recs, IPAddress to, uint16_t port,
                    bool goodbye = false) {
    if (recs.empty()) return false;
    Writer w(_out, sizeof(_out));
    w.u16(id);
    w.u16(0x8400);  // response, authoritative
    w.u16(0);
    w.u16((uint16_t)recs.size());
    w.u16(0);
    w.u16(0);
    for (auto& r : recs) writeRecord(w, r, goodbye);
    if (w.overflow()) return false;
    return sendMessage(_out, w.pos, to, port);
  }

  std::vector<OutRec> allRecords() const {
    std::vector<OutRec> v;
    if (hasLocalIP()) pushUnique(v, KIND_A, 0);
    for (size_t i = 0; i < _services.size(); i++) {
      pushUnique(v, KIND_PTR, i);
      pushUnique(v, KIND_SRV, i);
      pushUnique(v, KIND_TXT, i);
      for (size_t j = 0; j < _services[i].subtypes.size(); j++) pushUnique(v, KIND_SUBTYPE, i, j);
    }
    return v;
  }

  // Tells the other devices to discard a service (RFC 6762, section 10.1). One message for each
  // service, so that it fits whenever the answer to a query for the service does.
  void sendGoodbye(size_t svc) {
    std::vector<OutRec> v;
    pushUnique(v, KIND_PTR, svc);
    for (size_t j = 0; j < _services[svc].subtypes.size(); j++) pushUnique(v, KIND_SUBTYPE, svc, j);
    pushUnique(v, KIND_SRV, svc);
    pushUnique(v, KIND_TXT, svc);
    sendResponse(0, v, group(), MDNS_PORT, true);
  }

  // Tells the other devices to discard the address of the hostname
  void sendHostGoodbye() {
    std::vector<OutRec> v;
    pushUnique(v, KIND_A, 0);
    sendResponse(0, v, group(), MDNS_PORT, true);
  }

  // Changes the default instance name: goodbye for the services which were announced with the old one
  void changeInstanceName(const String& name) {
    if (_running && !name.equalsIgnoreCase(_instanceName)) {
      for (size_t i = 0; i < _services.size(); i++)
        if (_services[i].instance.length() == 0) sendGoodbye(i);
    }
    _instanceName = name;
  }

  void announce() {
    sendResponse(0, allRecords(), group(), MDNS_PORT);
    _announcesLeft--;
    _nextAnnounce = millis() + 1000;
  }

  void addAnswers(const String& qname, uint16_t qtype, std::vector<OutRec>& out) const {
    bool any = qtype == TYPE_ANY;
    if (hasLocalIP() && (any || qtype == TYPE_A) && qname.equalsIgnoreCase(hostFQDN()))
      pushUnique(out, KIND_A, 0);
    for (size_t i = 0; i < _services.size(); i++) {
      const Service& s = _services[i];
      if (qname.equalsIgnoreCase(svcType(s.service, s.proto)) && (any || qtype == TYPE_PTR)) {
        pushUnique(out, KIND_PTR, i);
        pushUnique(out, KIND_SRV, i);
        pushUnique(out, KIND_TXT, i);
        if (hasLocalIP()) pushUnique(out, KIND_A, 0);
      }
      for (size_t j = 0; j < s.subtypes.size(); j++) {
        if (!(any || qtype == TYPE_PTR) || !qname.equalsIgnoreCase(subFQDN(s, j))) continue;
        pushUnique(out, KIND_SUBTYPE, i, j);
        pushUnique(out, KIND_SRV, i);
        pushUnique(out, KIND_TXT, i);
        if (hasLocalIP()) pushUnique(out, KIND_A, 0);
      }
      if (qname.equalsIgnoreCase(instFQDN(s))) {
        if (any || qtype == TYPE_SRV) {
          pushUnique(out, KIND_SRV, i);
          if (hasLocalIP()) pushUnique(out, KIND_A, 0);
        }
        if (any || qtype == TYPE_TXT) pushUnique(out, KIND_TXT, i);
      }
    }
  }

  // Answers the questions of an incoming query
  void handleQuery(const uint8_t* m, size_t len, IPAddress from, uint16_t fromPort) {
    if (len < 12) return;
    uint16_t id = rd16(m);
    uint16_t flags = rd16(m + 2);
    if (flags & 0x8000) return;  // is a response, not a query
    if (flags & 0x7800) return;  // only standard queries (opcode 0) are answered
    uint16_t qd = rd16(m + 4);
    size_t off = 12;
    std::vector<OutRec> out;
    for (uint16_t q = 0; q < qd; q++) {
      String qname;
      if (!readName(m, len, off, qname)) return;
      if (off + 4 > len) return;
      uint16_t qtype = rd16(m + off);
      off += 4;
      addAnswers(qname, qtype, out);
    }
    if (out.empty()) return;
    if (fromPort != MDNS_PORT) {
      sendResponse(id, out, from, fromPort);  // legacy unicast query
    } else {
      sendResponse(0, out, group(), MDNS_PORT);
    }
  }

  bool sendQuery(const char* name, uint16_t type) {
    Writer w(_out, sizeof(_out));
    w.u16(0);
    w.u16(0);  // standard query
    w.u16(1);
    w.u16(0);
    w.u16(0);
    w.u16(0);
    w.name(name);
    w.u16(type);
    w.u16(CLASS_IN);
    if (w.overflow()) return false;
    return sendMessage(_out, w.pos, group(), MDNS_PORT);
  }

  // Parses all resource records of a response message
  static void parseRecords(const uint8_t* m, size_t len, std::vector<Rec>& recs) {
    if (len < 12) return;
    uint16_t qd = rd16(m + 4);
    uint16_t an = rd16(m + 6);
    uint16_t ns = rd16(m + 8);
    uint16_t ar = rd16(m + 10);
    size_t off = 12;
    for (uint16_t q = 0; q < qd; q++) {
      String n;
      if (!readName(m, len, off, n)) return;
      off += 4;
      if (off > len) return;
    }
    uint32_t total = (uint32_t)an + ns + ar;
    for (uint32_t i = 0; i < total; i++) {
      Rec r;
      if (!readName(m, len, off, r.name)) return;
      if (off + 10 > len) return;
      r.type = rd16(m + off);
      r.ttl = ((uint32_t)rd16(m + off + 4) << 16) | rd16(m + off + 6);
      uint16_t rdlen = rd16(m + off + 8);
      off += 10;
      if (off + rdlen > len) return;
      size_t end = off + rdlen;
      switch (r.type) {
        case TYPE_A:
          if (rdlen == 4) r.ip = IPAddress(m[off], m[off + 1], m[off + 2], m[off + 3]);
          break;
        case TYPE_PTR: {
          size_t p = off;
          readName(m, len, p, r.target);
          break;
        }
        case TYPE_SRV: {
          if (rdlen >= 6) {
            r.port = rd16(m + off + 4);
            size_t p = off + 6;
            readName(m, len, p, r.target);
          }
          break;
        }
        case TYPE_TXT: {
          size_t p = off;
          while (p < end) {
            uint8_t l = m[p++];
            if (p + l > end) break;
            String e;
            for (size_t k = 0; k < l; k++) e += (char)m[p + k];
            p += l;
            TxtEntry t;
            int eq = e.indexOf('=');
            if (eq < 0) {
              t.key = e;
            } else {
              t.key = e.substring(0, eq);
              t.value = e.substring(eq + 1);
            }
            r.txt.push_back(t);
          }
          break;
        }
        default:
          break;
      }
      recs.push_back(r);
      off = end;
    }
  }

  // Adds the records of a response; a record replaces the one of the same name and type. Our own
  // records (heard back from the multicast group) do not replace a record of another device: when two
  // devices use the same name, the query results keep the other device's address, port and TXT.
  // A goodbye (TTL 0) removes the record with the same data.
  void mergeRecords(const uint8_t* m, size_t len, std::vector<Rec>& recs) const {
    std::vector<Rec> fresh;
    parseRecords(m, len, fresh);
    for (auto& r : fresh) {
      if (r.ttl == 0) {
        for (size_t i = recs.size(); i-- > 0;)
          if (isSameRecord(recs[i], r)) recs.erase(recs.begin() + i);
        continue;
      }
      bool found = false;
      for (auto& old : recs) {
        if (old.type == r.type && old.name.equalsIgnoreCase(r.name) &&
            (r.type != TYPE_PTR || old.target.equalsIgnoreCase(r.target))) {
          if (!isOwnRecord(r)) old = r;
          found = true;
          break;
        }
      }
      if (!found) recs.push_back(r);
    }
  }

  static bool isSameTxt(const std::vector<TxtEntry>& a, const std::vector<TxtEntry>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
      if (a[i].key != b[i].key || a[i].value != b[i].value) return false;
    return true;
  }

  // True when both records have the same name, type and data
  static bool isSameRecord(const Rec& a, const Rec& b) {
    return a.type == b.type && a.name.equalsIgnoreCase(b.name) && a.target.equalsIgnoreCase(b.target) &&
           a.port == b.port && a.ip == b.ip && isSameTxt(a.txt, b.txt);
  }

  // True when r is one of the records this responder sends (the same name and data)
  bool isOwnRecord(const Rec& r) const {
    if (r.type == TYPE_A) return r.name.equalsIgnoreCase(hostFQDN()) && r.ip == _ip;
    for (const auto& s : _services) {
      if (!r.name.equalsIgnoreCase(instFQDN(s))) continue;
      if (r.type == TYPE_SRV && r.port == s.port && r.target.equalsIgnoreCase(hostFQDN())) return true;
      if (r.type == TYPE_TXT && isSameTxt(r.txt, s.txt)) return true;
    }
    return false;
  }

  // Receives packets for timeout ms; collects records of responses, answers queries
  // timeout 0: only the packets that are there now (at most 8)
  void collect(uint32_t timeout, std::vector<Rec>& recs) {
    unsigned long start = millis();
    int quick = 0;
    while (timeout == 0 ? quick++ < 8 : (uint32_t)(millis() - start) < timeout) {
      IPAddress from;
      uint16_t port = 0;
      int n = receivePacket(from, port);
      if (n >= 12) {
        if (rd16(_in + 2) & 0x8000) {
          mergeRecords(_in, n, recs);
        } else {
          handleQuery(_in, n, from, port);
        }
      } else if (timeout == 0) {
        break;
      } else {
        delay(1);
      }
    }
  }

  // ------------------------------------------------------------ state

  UDP* _udpRef = nullptr;  // Original UDP reference (never modified)
  UDP* _udp = nullptr;     // Working UDP pointer (may be nulled by end())
  bool _running = false;
  String _hostname;
  String _instanceName;
  IPAddress _ip;
  uint32_t _ttl = 120;
  std::vector<Service> _services;
  std::vector<QueryResult> _results;
  String _queryType;            // the service of startQueryService(), "" when none runs
  std::vector<Rec> _queryRecs;  // the records collected for it
  int _announcesLeft = 0;
  unsigned long _nextAnnounce = 0;
  uint8_t _in[TINY_MDNS_MAX_PACKET];
  uint8_t _out[TINY_MDNS_MAX_PACKET];
};

}  // namespace tinymdns

// For convenience, make TinyMDNS available in global namespace
using tinymdns::TinyMDNS;
