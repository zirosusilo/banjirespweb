#include <iostream>
#include <limits>
#include <map>
#include "fake_platform.h"
#include "siaga_lora_rx.ino"

static void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
static uint32_t elapsed32(uint32_t now, uint32_t then) { return now - then; }
static std::string makeFrame(unsigned sequence, bool corrupt = false) {
  const std::string body = "GPS=FIX,LAT=-6.200000,LON=106.816666,DIST=12.5,STATUS=" +
    std::string(sequence % 4 == 0 ? "BAHAYA" : sequence % 4 == 1 ? "WASPADA" : "AMAN") +
    ",PUMP=OFF,SEQ=" + std::to_string(sequence);
  // Independent compact Modbus reference for the generated wire frames.
  uint16_t crc = 0xffff;
  for (unsigned char byte : body) {
    crc ^= byte;
    for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xa001 : 0);
  }
  char suffix[12]; std::snprintf(suffix, sizeof(suffix), ",CRC=%04X\n", crc ^ (corrupt ? 1 : 0));
  return body + suffix;
}
static unsigned fieldNumber(const std::string &request, const std::string &key) {
  const auto at = request.find(key);
  require(at != std::string::npos, "request missing numeric field");
  return static_cast<unsigned>(std::stoul(request.substr(at + key.size())));
}
static std::string header(const std::string &request, const std::string &name) {
  const auto at = request.find("\r\n" + name + ": ");
  require(at != std::string::npos, "missing authentication header");
  const auto start = at + name.size() + 4;
  return request.substr(start, request.find("\r\n", start) - start);
}

struct Model {
  std::string scenario;
  uint64_t elapsed = 0, nextFrame = 1, frameStarted = 0, completedAt = 0;
  unsigned period = 500, nextSequence = 1, completedSequence = 0, validFrames = 0, corruptFrames = 0;
  unsigned wireCredit = 0, framePosition = 0, posts = 0, sessions = 0, rejected = 0, failedConnects = 0;
  unsigned maxLoopMs = 0, maxQueue = 0, maxPcbs = 0, maxPbufs = 0, invalidProcessed = 0;
  unsigned lastPostSequence = 0, responsePosition = 0, observedConnections = 0, requestNumber = 0;
  uint64_t requestStarted = 0, lastResponse = 0;
  bool input = true, hasWifi = true, faults = false, connected = false, requestInspected = false;
  bool sentThisResponse = false;
  std::string frame, response;
  std::map<std::string, unsigned> counters;
  std::vector<uint64_t> attemptAt;

  explicit Model(std::string name) : scenario(std::move(name)) {
    Serial.chargeWireTime = true;
    fakeRecordEvents = false;
    WiFi.state = 0;
    Wire.present = scenario != "usb-only";
    lcd.initDelay = 1050;
    if (scenario == "usb-only") input = false;
    if (scenario == "lcd-startup" || scenario == "full-uart") period = 0;
    if (scenario == "wifi-absent") hasWifi = false;
    if (scenario == "network-failures") faults = true;
    if (scenario == "rollover") fakeNow = 0xffffe000u;
    fakeTimeHook = [this] { tick(); };
  }
  ~Model() { fakeTimeHook = {}; telemetryClient.abort(); }

  void tick() {
    ++elapsed;
    if (wifiStarted) {
      const bool outage = faults && elapsed % 90000 >= 45000 && elapsed % 90000 < 65000;
      WiFi.state = hasWifi && !outage ? WL_CONNECTED : 0;
    }
    if (!input || !LoRaSerial.started) return;
    wireCredit += 9600;
    if (wireCredit < 10000) return;
    wireCredit -= 10000;
    if (frame.empty()) {
      if (elapsed < nextFrame) return;
      frameStarted = elapsed;
      const bool bad = scenario == "malformed-input" && nextSequence % 3 == 0;
      frame = makeFrame(nextSequence++, bad);
      if (bad) ++corruptFrames;
      framePosition = 0;
    }
    LoRaSerial.feed(frame.substr(framePosition++, 1));
    maxQueue = std::max(maxQueue, static_cast<unsigned>(LoRaSerial.bytes.size()));
    if (framePosition == frame.size()) {
      completedSequence = nextSequence - 1;
      completedAt = elapsed;
      if (scenario != "malformed-input" || completedSequence % 3 != 0) ++validFrames;
      frame.clear();
      nextFrame = period ? frameStarted + period : elapsed;
    }
  }

  void network() {
    if (discoveryStarted && discoveryUdp.packets.empty() && hasWifi && WiFi.state == WL_CONNECTED) {
      // A few unrelated datagrams precede the real reply after each rediscovery.
      discoveryUdp.packets.push_back("unrelated");
      discoveryUdp.packets.push_back("SIAGA-SERVER");
    }
    if (fakeConnectTimes.size() != observedConnections) {
      observedConnections = static_cast<unsigned>(fakeConnectTimes.size());
      attemptAt.push_back(elapsed);
      requestStarted = elapsed;
      fakeWritten.clear(); response.clear(); responsePosition = 0;
      connected = requestInspected = sentThisResponse = false;
      ++requestNumber;
    }
    if (fakePcbs.empty()) return;
    maxPcbs = std::max(maxPcbs, static_cast<unsigned>(fakePcbs.size()));
    const unsigned behavior = faults ? requestNumber % 9 : 0;
    if (!connected && elapsed - requestStarted >= 25) {
      if (behavior == 1) { ++failedConnects; connected = true; return; }
      if (behavior == 2) {
        auto *pcb = fakePcbs.back(); auto callback = pcb->error; void *argument = pcb->argument;
        tcp_abort(pcb); callback(argument, ERR_CONN); connected = true; ++failedConnects; return;
      }
      fakeConnected(); connected = true;
    }
    if (!requestInspected && telemetryPhase == TELEMETRY_RESPONSE) {
      requestInspected = true;
      require(header(fakeWritten, "X-API-Key") == SIAGA_API_KEY, "API key missing or altered");
      if (fakeWritten.find("GET /api/session ") == 0) {
        ++sessions;
        response = "HTTP/1.1 200 OK\r\nContent-Length: 32\r\n\r\n" + std::string(32, 'a');
      } else {
        require(fakeWritten.find("POST /api/sensor ") == 0, "unexpected HTTP request");
        const auto split = fakeWritten.find("\r\n\r\n");
        require(split != std::string::npos, "request delimiter missing");
        require(fieldNumber(fakeWritten, "Content-Length: ") == fakeWritten.size() - split - 4, "body length mismatch");
        require(header(fakeWritten, "X-Server-Nonce") == std::string(32, 'a'), "wrong server nonce");
        require(header(fakeWritten, "X-Signature").size() == 64, "signature omitted");
        const unsigned counter = fieldNumber(fakeWritten, "X-Counter: ");
        auto &previous = counters[header(fakeWritten, "X-Device-Boot")];
        require(counter > previous, "counter reused or moved backwards"); previous = counter;
        const auto seq = fieldNumber(fakeWritten, "\"seq\":");
        require(seq >= lastPostSequence, "old history queued instead of latest reading");
        require(seq <= sequenceNumber && sequenceNumber - seq <= 2, "request used stale sample");
        lastPostSequence = seq;
        ++posts;
        response = "HTTP/1.1 204 No Content\r\n\r\n";
        if (behavior == 3) { response = "HTTP/1.1 409 Conflict\r\n\r\n"; ++rejected; }
      }
      if (behavior == 4) response = "HTTP/1.1 503 Unavailable\r\n\r\n";
      if (behavior == 5) response = "HTTP/1.1 204 No Content\r\nX: " + std::string(4100, 'x');
      if (behavior == 6) response.clear(); // Established socket that never responds.
      if (behavior == 7) {
        fakeReceive(std::string(1537, 'x'));
        require(fakePcbs.empty() && !fakePbufs, "oversized TCP input leaked buffers");
        return;
      }
      lastResponse = elapsed;
    }
    if (requestInspected && responsePosition < response.size() && elapsed - lastResponse >= 3) {
      const size_t length = std::min<size_t>(7, response.size() - responsePosition);
      fakeReceive(response.substr(responsePosition, length));
      responsePosition += static_cast<unsigned>(length); lastResponse = elapsed;
      maxPbufs = std::max(maxPbufs, static_cast<unsigned>(fakePbufs));
      if (behavior == 8 && !sentThisResponse) {
        sentThisResponse = true;
        auto *pcb = fakePcbs.back(); pcb->receive(pcb->argument, pcb, nullptr, ERR_OK);
      }
    }
  }

  void step() {
    const uint32_t before = fakeNow;
    loop();
    maxLoopMs = std::max(maxLoopMs, elapsed32(fakeNow, before));
    if (scenario == "malformed-input" && sequenceNumber && sequenceNumber % 3 == 0) ++invalidProcessed;
    network();
  }
  void until(uint64_t target) { while (elapsed < target) step(); }

  void verifyCadence() const {
    for (size_t i = 1; i < fakeConnectTimes.size(); ++i)
      require(elapsed32(fakeConnectTimes[i], fakeConnectTimes[i - 1]) >= 3000, "3-second request cap bypassed");
    require(!WiFi.begins.empty(), "station never started");
    require(elapsed32(WiFi.begins.front(), telemetryPreparedAt) >= 3000, "WiFi started before delay");
    for (size_t i = 1; i < WiFi.begins.size(); ++i)
      require(elapsed32(WiFi.begins[i], WiFi.begins[i - 1]) >= 30000, "WiFi retry storm");
    require(WiFi.wifiMode == WIFI_STA && WiFi.sleepMode == WIFI_MODEM_SLEEP &&
      WiFi.outputPower == 17.5f && !WiFi.persistence && !WiFi.automaticReconnect, "incorrect station options");
  }
  void report() const {
    std::cout << "{\"name\":\"" << scenario << "\",\"modeledMs\":" << elapsed
      << ",\"validFramesEmitted\":" << validFrames << ",\"corruptFramesEmitted\":" << corruptFrames
      << ",\"lastReceivedSeq\":" << sequenceNumber << ",\"lastWireSeq\":" << completedSequence
      << ",\"validFramesProcessed\":" << Serial.validPacketLogs << ",\"badCrcRejected\":" << Serial.badCrcLogs
      << ",\"rxHighWaterBytes\":" << maxQueue << ",\"rxDroppedBytes\":" << LoRaSerial.droppedBytes
      << ",\"injectedFloodBytes\":" << (scenario == "malformed-input" ? 1700 : 0)
      << ",\"serialLogBytes\":" << Serial.totalBytes << ",\"httpAttempts\":" << fakeConnectTimes.size()
      << ",\"sessionRequests\":" << sessions << ",\"postRequests\":" << posts
      << ",\"replayRejections\":" << rejected << ",\"failedConnects\":" << failedConnects
      << ",\"wifiStarts\":" << WiFi.begins.size() << ",\"modeledMaxLoopMs\":" << maxLoopMs
      << ",\"maxTcpPcbs\":" << maxPcbs << ",\"maxPbufs\":" << maxPbufs << "}\n";
  }
};

int main(int argc, char **argv) {
  try {
    require(argc == 2, "specify simulation scenario");
    static_assert(SIAGA_SEND_INTERVAL_MS == 3000 && SIAGA_WIFI_STARTUP_MS == 3000,
      "Traffic simulation must use production defaults");
    Model model(argv[1]);
    setup();
    require(fakePins[BUZZER_PIN] == LOW || loraConnected, "buzzer enabled without LoRa");
    require(Serial.output.find("Reset: Power on") != std::string::npos, "reset reason missing");
    require(WiFi.begins.empty() && WiFi.wifiMode == WIFI_OFF, "WiFi enabled during setup");
    if (model.scenario == "usb-only") {
      require(!lcdPresent && lcd.initializations == 0, "absent LCD initialized");
      model.until(60000);
      require(!loraConnected && fakePins[BUZZER_PIN] == LOW && fakeConnectTimes.empty(), "USB-only state not idle");
    } else {
      require(lcdPresent && lcd.initializations == 1, "present LCD not initialized");
      if (model.scenario == "lcd-startup" || model.scenario == "full-uart") {
        require(LoRaSerial.droppedBytes > 0, "full UART input did not expose LCD startup pause");
        const auto dropped = LoRaSerial.droppedBytes;
        if (model.scenario == "full-uart") model.until(60000);
        model.period = 500;
        model.until(model.elapsed + 15000);
        require(LoRaSerial.droppedBytes == dropped, "post-startup RX overflow");
        require(model.completedSequence - sequenceNumber <= 1, "startup overflow did not recover");
      } else if (model.scenario == "counter-renewal") {
        model.until(12000);
        require(model.posts > 0, "initial POST never sent");
        const std::string oldBoot = deviceBoot;
        httpCounter = 0xffffffffu;
        model.until(22000);
        require(oldBoot != deviceBoot && httpCounter < 10, "counter limit failed to renew device boot");
        require(model.counters.size() == 2, "renewed boot not used in requests");
      } else {
        model.until(model.scenario == "steady-hour" ? 3600000 : model.scenario == "network-failures" ? 600000 : 120000);
      }
      require(!model.invalidProcessed, "bad CRC changed receiver state");
      if (model.hasWifi) require(model.posts > 0, "working network never produced POST");
      else require(fakeConnectTimes.empty() && sequenceNumber > 200, "missing WiFi blocked LoRa");
      if (model.faults) require(model.sessions > 2 && model.rejected > 0 && model.failedConnects > 0,
        "network faults not exercised");
      if (model.scenario != "lcd-startup" && model.scenario != "full-uart")
        require(!LoRaSerial.droppedBytes, "RX overflow at 2 packets/second");
      if (model.scenario != "lcd-startup" && model.scenario != "full-uart")
        require(Serial.validPacketLogs == model.validFrames, "valid frame was lost or processed twice");
      if (model.scenario == "rollover") require(fakeNow < 200000, "clock failed to wrap");
      if (model.scenario == "malformed-input") {
        require(Serial.badCrcLogs == model.corruptFrames, "corrupt frame was not rejected exactly once");
        require(model.corruptFrames > 50 && Serial.output.find("CRC TIDAK COCOK") != std::string::npos, "bad CRC path untested");
        model.input = false;
        LoRaSerial.capacity = 4096;
        LoRaSerial.feed(std::string(1700, 'x'));
        const size_t before = LoRaSerial.readBytes;
        receiveLoRa();
        require(LoRaSerial.readBytes - before == 512 && LoRaSerial.available() > 0, "receive call is unbounded");
        while (LoRaSerial.available()) receiveLoRa();
        LoRaSerial.feed(makeFrame(100000)); receiveLoRa();
        require(sequenceNumber == 100000, "overlong input failed to resynchronize");
        // Invalid UDP flood cannot consume the entire datagram queue in one pass.
        telemetryClient.abort(); telemetryPhase = TELEMETRY_IDLE;
        serverIpReady = false; discoveryStarted = false;
        for (int i = 0; i < 100; ++i) discoveryUdp.packets.push_back(std::string(200, 'z'));
        updateTelemetry();
        require(discoveryUdp.packets.size() == 98 && !serverIpReady, "UDP flood work unbounded");
      }
      // When the transmitter stops, local timeout must still silence the physical alarm.
      model.input = false;
      LoRaSerial.bytes.clear(); receivedPacket[0] = '\0'; receivedPacketLength = 0;
      model.until(model.elapsed + 2200);
      require(!loraConnected && fakePins[BUZZER_PIN] == LOW, "transmitter loss did not silence buzzer");
    }
    model.verifyCadence();
    telemetryClient.abort();
    require(fakePcbs.empty() && !fakePbufs, "simulation leaked TCP objects");
    model.report();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL " << (argc > 1 ? argv[1] : "scenario") << ": " << error.what() << '\n';
    return 1;
  }
}
