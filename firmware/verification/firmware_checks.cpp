#include <chrono>
#include <functional>
#include <iomanip>
#include <iostream>
#include <random>
#include "fake_platform.h"
#include "siaga_lora_rx.ino"
#include "baseline_crc.h"

static unsigned passed = 0;
static volatile uint32_t benchmarkSink = 0;
static void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
static void check(const char *name, const std::function<void()> &body) {
  body(); ++passed; std::cerr << "PASS " << name << '\n';
}
static std::string frame(const std::string &body) {
  char crc[12]; std::snprintf(crc, sizeof(crc), ",CRC=%04X\n", originalCRC16(String(body)));
  return body + crc;
}
static std::string body(unsigned sequence, const char *distance = "12.5", const char *status = "AMAN") {
  return "GPS=FIX,LAT=-6.200000,LON=106.816666,DIST=" + std::string(distance) +
    ",STATUS=" + status + ",PUMP=OFF,SEQ=" + std::to_string(sequence);
}
static siaga::HttpResponse::Result parseResponse(const std::string &text, bool session) {
  siaga::HttpResponse parser; parser.reset(session);
  for (char c : text) {
    const auto result = parser.consume(c);
    if (result != siaga::HttpResponse::MORE) return result;
  }
  return siaga::HttpResponse::MORE;
}
static void resetNetwork() {
  telemetryClient.abort();
  telemetryPhase = TELEMETRY_IDLE; serverIp = IPAddress(192, 168, 1, 10);
  serverIpReady = true; serverIpStatic = true; networkReady = true;
  serverNonce[0] = 0; httpCounter = 0; httpFailures = 0;
  haveSequence = false; telemetryPending = false; lastHttpAttempt = 0;
  fakeNow = 10000; WiFi.state = WL_CONNECTED;
  receivedPacket = ""; LoRaSerial.bytes.clear(); fakeWritten.clear();
  fakeWriteResult = ERR_OK; fakeConnectResult = ERR_OK;
  require(fakePcbs.empty() && !fakePbufs, "network fixture leaked memory");
}
static void enqueue(unsigned seq) {
  require(processPacket(String(frame(body(seq)))), "valid frame rejected"); queueTelemetry();
}
static void startRequest() {
  updateTelemetry(); require(telemetryPhase == TELEMETRY_CONNECT, "connection did not start");
  fakeConnected(); updateTelemetry();
  require(telemetryPhase == TELEMETRY_SEND, "request not prepared");
  while (telemetryPhase == TELEMETRY_SEND) updateTelemetry();
  require(telemetryPhase == TELEMETRY_RESPONSE, "request not sent");
}

static void correctness() {
  check("CRC matches original over golden vector and 10000 random packets", [] {
    require(calculateCRC16(String("123456789")) == 0x4b37, "Modbus golden vector");
    require(calculateCRC16(String("")) == 0xffff, "empty CRC");
    std::mt19937 random(101);
    for (unsigned i = 0; i < 10000; ++i) {
      std::string bytes(random() % 251, '\0');
      for (char &c : bytes) c = static_cast<char>(random());
      String packet(bytes);
      require(calculateCRC16(packet) == originalCRC16(packet), "CRC differs from baseline");
    }
  });
  check("buzzer is low before serial and LCD; startup continues receiving LoRa", [] {
    fakeEvents.clear(); LoRaSerial.feed(frame(body(7))); setup();
    require(fakeEvents[0] == "pin:16:0" && fakeEvents[1] == "mode:16", "late buzzer setup");
    require(fakePins[BUZZER_PIN] == LOW && loraConnected && sequenceNumber == 7, "startup frame not processed");
  });
  check("field lookup handles missing, repeated and empty keys", [] {
    require(getField("GPS=FIX,LAT=1,LON=2", "LAT") == "1", "field extraction");
    require(getField("LATX=0,LAT=2", "LAT") == "2", "partial key");
    require(getField("GPS=FIX", "LAT") == "", "missing field");
    require(getField("", "") == "" && getField("A=1", "") == "1", "empty key");
  });
  check("packet validation keeps valid enums and rejects corrupt or nonfinite input", [] {
    for (const char *status : {"AMAN", "WASPADA", "BAHAYA", "GANGGUAN"}) {
      require(processPacket(String(frame(body(12, "0.25", status)))), "status enum");
    }
    for (const char *distance : {"nan", "inf", "-inf", "1e100", "-2", "oops"}) {
      require(!processPacket(String(frame(body(12, distance)))), "invalid distance accepted");
    }
    auto valid = frame(body(11)); valid[5] = 'X';
    require(!processPacket(String(valid)), "bad CRC accepted");
    for (const char *seq : {"-1", "+1", "4294967296", "1x", ""}) {
      auto text = body(1); text.replace(text.rfind("SEQ=") + 4, std::string::npos, seq);
      require(!processPacket(String(frame(text))), "invalid sequence accepted");
    }
    require(processPacket(String(frame(body(0)))), "zero sequence rejected");
    auto text = body(1); text.replace(text.rfind("SEQ=") + 4, std::string::npos, "4294967295");
    require(processPacket(String(frame(text))), "maximum sequence rejected");
  });
  check("frame recovery handles merged, overlong and overflowed serial input", [] {
    receivedPacket = "";
    LoRaSerial.feed("GPS=FIX,LAT=broken" + frame(body(21))); receiveLoRa();
    require(sequenceNumber == 21, "merged frame recovery");
    LoRaSerial.feed(std::string(300, 'x') + frame(body(22))); receiveLoRa();
    require(sequenceNumber == 22, "overlong frame recovery");
    LoRaSerial.overrun = true; LoRaSerial.feed("junk" + frame(body(23))); receiveLoRa();
    require(sequenceNumber == 23, "overflow recovery");
    LoRaSerial.feed("GPS=FI"); receiveLoRa();
    LoRaSerial.feed(frame(body(24)).substr(6)); receiveLoRa();
    require(sequenceNumber == 24, "fragmented frame recovery");
    LoRaSerial.feed(frame(body(25))); receiveLoRa(); require(sequenceNumber == 25, "next frame lost");
  });
  check("coordinates match backend boundaries and reject JSON injection", [] {
    for (const char *text : {"0", "-0", "90", "-90.000000000000", "000.1", "89.999999999999"})
      require(siaga::validCoordinate(text, std::strlen(text), 90), "valid latitude");
    for (const char *text : {"", ".5", "1.", "90.000000000001", "91", "1e2", "nan", "1\"", "1\r\n", "0000", "1.1234567890123"})
      require(!siaga::validCoordinate(text, std::strlen(text), 90), "invalid coordinate");
  });
  check("maximum request fits fixed buffer and invalid sample or short buffer fails closed", [] {
    siaga::TelemetrySigner signer; signer.begin(SIAGA_SIGNING_KEY);
    char request[768];
    const std::string key(128, 'Z'), nonce(32, 'a');
    siaga::TelemetrySample sample = {"NOFIX", "-090.000000000000", "-180.000000000000", 100000, "GANGGUAN", "OFF", 0xffffffffu};
    require(siaga::buildHttpRequest(request, sizeof(request), "255.255.255.255", 65535, key.c_str(),
      nonce.c_str(), "1234567890abcdef", 0xffffffffu, signer, sample) > 0, "maximum request overflow");
    require(!siaga::buildHttpRequest(request, 100, "127.0.0.1", 3000, key.c_str(),
      nonce.c_str(), "1234567890abcdef", 1, signer, sample), "short buffer accepted");
    sample.lat = "1\"";
    require(!siaga::buildHttpRequest(request, sizeof(request), "127.0.0.1", 3000, key.c_str(),
      nonce.c_str(), "1234567890abcdef", 1, signer, sample), "injection sample accepted");
    sample.lat = "0"; sample.distance = -1; sample.status = "AMAN";
    require(!siaga::validSample(sample), "inconsistent fault sample");
  });
  check("HTTP parser accepts fragmented session and 204, rejects malformed or oversized response", [] {
    require(parseResponse("HTTP/1.1 204 No Content\r\nX: 1\r\n\r\n", false) == siaga::HttpResponse::ACCEPTED, "204 response");
    siaga::HttpResponse parser; parser.reset(true);
    const std::string nonce(32, 'a');
    for (char c : std::string("HTTP/1.1 200 OK\r\nContent-Length: 32\r\n\r\n") + nonce)
      parser.consume(c);
    require(std::strcmp(parser.nonce(), nonce.c_str()) == 0, "fragmented nonce");
    require(parseResponse("HTTP/1.1 200 OK\r\n\r\n" + std::string(31, 'a'), true) == siaga::HttpResponse::MORE, "short nonce");
    for (const auto &text : {std::string("BAD 200 OK\r\n\r\n"), std::string("HTTP/1.1 409 Conflict\r\n\r\n"),
         std::string("HTTP/1.1 204") + std::string(70, 'x') + "\n", std::string("HTTP/1.1 204 No Content\r\nX: ") + std::string(4100, 'x')})
      require(parseResponse(text, false) == siaga::HttpResponse::REJECTED, "bad HTTP accepted");
    require(parseResponse("HTTP/1.1 200 OK\r\n\r\nZ", true) == siaga::HttpResponse::REJECTED, "invalid nonce alphabet");
  });
  check("TCP is asynchronous and respects connect deadline, send capacity and ERR_MEM", [] {
    resetNetwork(); TelemetryTcp client;
    const uint32_t started = fakeNow;
    require(client.connect(serverIp, 3000) && !client.connected() && fakeNow == started, "blocking connect");
    fakeNow += 499; client.poll(); require(client.active(), "early timeout");
    ++fakeNow; client.poll(); require(!client.active(), "missing timeout");
    fakeNow = 0xffffff00u; require(client.connect(serverIp, 3000), "wrap connect");
    fakeNow += 500; client.poll(); require(!client.active(), "timeout wraparound");
    require(client.connect(serverIp, 3000), "reconnect"); fakeConnected();
    const std::string text(300, 'x');
    fakePcbs.back()->capacity = 12; require(client.write(text.data(), text.size()) == 12, "send capacity");
    fakePcbs.back()->capacity = 512; require(client.write(text.data(), text.size()) == 256, "chunk limit");
    fakeWriteResult = ERR_MEM; require(!client.write(text.data(), text.size()) && client.active(), "ERR_MEM retry");
    fakeWriteResult = ERR_CONN; require(!client.write(text.data(), text.size()) && !client.active(), "write error cleanup");
    fakeWriteResult = ERR_OK;
    fakeAllocationFailure = true; require(!client.connect(serverIp, 3000), "allocation failure"); fakeAllocationFailure = false;
    fakeConnectResult = ERR_CONN; require(!client.connect(serverIp, 3000) && fakePcbs.empty(), "connect error cleanup");
    fakeConnectResult = ERR_OK;
  });
  check("TCP chained pbuf ownership survives partial reads, FIN, reset, and oversized input", [] {
    resetNetwork(); TelemetryTcp client; require(client.connect(serverIp, 3000), "connect"); fakeConnected();
    auto *chain = fakeBuffer("abc"); pbuf_cat(chain, fakeBuffer("def"));
    auto *pcb = fakePcbs.back(); pcb->receive(pcb->argument, pcb, chain, ERR_OK);
    require(client.read() == 'a', "partial pbuf read"); fakeReceive("ghi");
    std::string output;
    while (client.available()) output += client.read();
    require(output == "bcdefghi" && fakePbufs == 0, "chained pbuf release");
    chain = fakeBuffer(""); pbuf_cat(chain, fakeBuffer("zero")); pbuf_cat(chain, fakeBuffer(""));
    pcb->receive(pcb->argument, pcb, chain, ERR_OK);
    output.clear(); while (client.available()) output += client.read();
    require(output == "zero" && fakePbufs == 0, "empty chain nodes");
    fakeReceive(""); require(!fakePbufs, "empty receive buffer leak");
    fakeReceive("tail"); pcb->receive(pcb->argument, pcb, nullptr, ERR_OK);
    require(!client.connected() && client.available() == 4, "FIN lost buffered data");
    client.abort(); require(!fakePbufs, "FIN buffer leak");
    client.connect(serverIp, 3000); fakeConnected(); fakeReceive("tail");
    pcb = fakePcbs.back(); auto error = pcb->error; void *arg = pcb->argument;
    tcp_abort(pcb); error(arg, ERR_CONN);
    require(!client.active() && client.available() == 4, "reset callback");
    client.abort(); require(!fakePbufs, "reset buffer leak");
    client.connect(serverIp, 3000); fakeConnected(); fakeReceive(std::string(1537, 'x'));
    require(!client.active() && !fakePbufs && fakePcbs.empty(), "oversized response cleanup");
  });
  check("session to POST flow preserves latest sample, throttle and replay counter", [] {
    resetNetwork(); enqueue(31); startRequest();
    require(fakeWritten.find("GET /api/session") == 0, "missing session request");
    fakeReceive("HTTP/1.1 200 OK\r\nContent-Length: 32\r\n\r\n" + std::string(32, 'a'));
    updateTelemetry(); require(telemetryPhase == TELEMETRY_IDLE && std::strlen(serverNonce) == 32, "session not stored");
    fakeNow = lastHttpAttempt + 999; updateTelemetry(); require(fakePcbs.empty(), "throttle bypassed");
    fakeNow++; fakeWritten.clear(); startRequest();
    require(fakeWritten.find("POST /api/sensor") == 0 && httpCounter == 1, "missing signed POST");
    require(fakeWritten.find("\"seq\":31") != std::string::npos, "wrong sample");
    enqueue(32); fakeReceive("HTTP/1.1 204 No Content\r\n\r\n"); updateTelemetry();
    require(telemetryPending && queuedSequence == 32 && !fakePbufs, "new sample lost during request");
    fakeNow = lastHttpAttempt + 1000; fakeWritten.clear(); startRequest();
    require(httpCounter == 2 && fakeWritten.find("\"seq\":32") != std::string::npos, "counter or latest sample");
    fakeReceive("HTTP/1.1 409 Conflict\r\n\r\n"); updateTelemetry();
    require(!serverNonce[0] && telemetryPending, "nonce renewal missing");
  });
  check("failed network yields to LoRa and recovers pending sample", [] {
    resetNetwork(); enqueue(41); updateTelemetry();
    fakeNow += 499; LoRaSerial.feed(frame(body(42))); loop();
    require(sequenceNumber == 42 && queuedSequence == 42, "LoRa starved by connect");
    updateTelemetry(); require(telemetryPhase == TELEMETRY_IDLE && telemetryPending, "deadline failed");
    fakeNow = lastHttpAttempt + 1000; updateTelemetry(); fakeConnected(); updateTelemetry();
    WiFi.state = 0; updateTelemetry();
    require(telemetryPhase == TELEMETRY_IDLE && telemetryPending && fakePcbs.empty(), "Wi-Fi disconnect cleanup");
    WiFi.state = WL_CONNECTED;
  });
  check("UDP discovery work is bounded and invalid packets do not select server", [] {
    resetNetwork(); serverIpStatic = false; serverIpReady = false; discoveryStarted = false;
    for (unsigned i = 0; i < 5; ++i) discoveryUdp.packets.push_back("bad reply");
    updateTelemetry(); require(discoveryUdp.packets.size() == 3 && !serverIpReady, "unbounded discovery");
    discoveryUdp.packets.clear(); discoveryUdp.packets.push_back("SIAGA-SERVER");
    updateTelemetry(); require(serverIpReady, "valid discovery rejected");
  });
  check("LCD, timeout and alarm patterns retain receiver behavior", [] {
    resetNetwork(); enqueue(51); displayGPS(); require(lcd.lines[0] == "GPS: TERHUBUNG", "GPS display");
    displayWater(); require(lcd.lines[0] == "Jarak: 12.5 cm", "water display");
    displaySystem(); require(lcd.lines[1] == "LoRa: OK #51", "system display");
    waterStatus = "BAHAYA"; buzzerState = false; lastBuzzerTime = fakeNow;
    fakeNow += 149; updateBuzzer(); require(!buzzerState, "early danger alarm");
    ++fakeNow; updateBuzzer(); require(buzzerState, "danger alarm missing");
    waterStatus = "WASPADA"; fakeNow += 499; updateBuzzer(); require(buzzerState, "early warning alarm");
    ++fakeNow; updateBuzzer(); require(!buzzerState, "warning alarm missing");
    fakeNow = lastPacketTime + 2001; checkLoRa(); updateBuzzer();
    require(!loraConnected && fakePins[BUZZER_PIN] == LOW, "stale alarm not muted");
  });
  telemetryClient.abort(); require(fakePcbs.empty() && !fakePbufs, "remaining network allocations");
}

using CrcFunction = uint16_t (*)(const String &);
static double measureCrc(CrcFunction function, const std::vector<String> &packets, unsigned rounds) {
  uint32_t sum = 0;
  const auto started = std::chrono::steady_clock::now();
  for (unsigned i = 0; i < rounds; ++i) sum += function(packets[i % packets.size()]);
  const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  benchmarkSink = sum; return elapsed;
}
static void benchmark() {
  std::vector<String> packets;
  for (unsigned i = 0; i < 64; ++i) packets.emplace_back(body(100 + i));
  constexpr unsigned rounds = 250000;
  std::vector<double> before, after;
  measureCrc(originalCRC16, packets, 1000); measureCrc(calculateCRC16, packets, 1000);
  for (unsigned i = 0; i < 9; ++i) {
    if (i % 2 == 0) { before.push_back(measureCrc(originalCRC16, packets, rounds)); after.push_back(measureCrc(calculateCRC16, packets, rounds)); }
    else { after.push_back(measureCrc(calculateCRC16, packets, rounds)); before.push_back(measureCrc(originalCRC16, packets, rounds)); }
  }
  auto median = [](std::vector<double> values) { std::sort(values.begin(), values.end()); return values[values.size() / 2]; };
  std::cout << std::fixed << std::setprecision(6) << "{\"checksPassed\":" << passed << ",\"crc\":{\"iterations\":" << rounds
    << ",\"packetBytes\":" << packets.front().length() << ",\"trials\":9,\"beforeMedianMs\":" << median(before)
    << ",\"afterMedianMs\":" << median(after) << ",\"beforeBestMs\":" << *std::min_element(before.begin(), before.end())
    << ",\"afterBestMs\":" << *std::min_element(after.begin(), after.end()) << ",\"speedup\":" << median(before) / median(after) << "}}\n";
}

int main(int argc, char **argv) {
  try {
    if (argc == 5 && std::string(argv[1]) == "--request") {
      siaga::TelemetrySigner signer; signer.begin(SIAGA_SIGNING_KEY);
      char request[896];
      const siaga::TelemetrySample sample = {"FIX", "-6.200000", "106.816666", 12.5f, "AMAN", "OFF", 101};
      const size_t length = siaga::buildHttpRequest(request, sizeof(request), "127.0.0.1", std::stoul(argv[3]),
        SIAGA_API_KEY, argv[2], "1234567890abcdef", std::stoul(argv[4]), signer, sample);
      require(length != 0, "request construction failed");
      // Hex menjaga byte CRLF tetap persis pada stdout Windows yang memakai mode teks.
      for (size_t i = 0; i < length; ++i)
        std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(static_cast<unsigned char>(request[i]));
      std::cout << '\n'; return 0;
    }
    correctness(); benchmark(); return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << '\n'; return 1;
  }
}
