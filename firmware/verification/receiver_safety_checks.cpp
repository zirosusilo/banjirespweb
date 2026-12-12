#include <cstdlib>
#include <iostream>
#include <new>
#include "fake_platform.h"
#include "siaga_lora_rx.ino"

static_assert(sizeof(lastPacketTime) == sizeof(uint32_t) && sizeof(lastLCDTime) == sizeof(uint32_t) &&
              sizeof(lastBuzzerTime) == sizeof(uint32_t), "Receiver millis timestamps must be 32-bit.");
static_assert(sizeof(telemetryPreparedAt) == sizeof(uint32_t) && sizeof(lastDiscoveryAt) == sizeof(uint32_t) &&
              sizeof(lastWifiTry) == sizeof(uint32_t) && sizeof(lastWifiLog) == sizeof(uint32_t) &&
              sizeof(lastHttpAttempt) == sizeof(uint32_t) && sizeof(httpStarted) == sizeof(uint32_t),
              "Telemetry millis timestamps must be 32-bit.");

static size_t heapAllocations = 0;

void *operator new(size_t size) {
  ++heapAllocations;
  if (void *memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}
void *operator new[](size_t size) {
  ++heapAllocations;
  if (void *memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, size_t) noexcept { std::free(memory); }

static void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

static size_t makePacketWithSequence(char (&packet)[251], const char *distance, const char *sequence,
                                     const char *gps = "FIX", const char *lat = "-6.200000",
                                     const char *lon = "106.816666", const char *status = "AMAN",
                                     const char *pump = "OFF") {
  const int bodyLength = std::snprintf(packet, sizeof(packet),
    "GPS=%s,LAT=%s,LON=%s,DIST=%s,STATUS=%s,PUMP=%s,SEQ=%s",
    gps, lat, lon, distance, status, pump, sequence);
  require(bodyLength > 0 && static_cast<size_t>(bodyLength) < sizeof(packet), "test body overflow");
  const uint16_t crc = calculateCRC16(packet, static_cast<size_t>(bodyLength));
  const int suffixLength = std::snprintf(packet + bodyLength, sizeof(packet) - bodyLength, ",CRC=%04X", crc);
  require(suffixLength == 9, "test CRC suffix overflow");
  return static_cast<size_t>(bodyLength + suffixLength);
}

static size_t makePacket(char (&packet)[251], const char *distance, unsigned sequence,
                         const char *gps = "FIX", const char *lat = "-6.200000",
                         const char *lon = "106.816666", const char *status = "AMAN",
                         const char *pump = "OFF") {
  char sequenceText[11];
  std::snprintf(sequenceText, sizeof(sequenceText), "%u", sequence);
  return makePacketWithSequence(packet, distance, sequenceText, gps, lat, lon, status, pump);
}

struct ReceiverStateSnapshot {
  char gps[sizeof(gpsStatus)];
  char lat[sizeof(latitude)];
  char lon[sizeof(longitude)];
  char status[sizeof(waterStatus)];
  char pump[sizeof(pumpStatus)];
  float distance;
  unsigned long sequence;
  unsigned long packetTime;
  bool connected;
};

static ReceiverStateSnapshot captureReceiverState() {
  ReceiverStateSnapshot state;
  std::memcpy(state.gps, gpsStatus, sizeof(gpsStatus));
  std::memcpy(state.lat, latitude, sizeof(latitude));
  std::memcpy(state.lon, longitude, sizeof(longitude));
  std::memcpy(state.status, waterStatus, sizeof(waterStatus));
  std::memcpy(state.pump, pumpStatus, sizeof(pumpStatus));
  state.distance = distanceCM;
  state.sequence = sequenceNumber;
  state.packetTime = lastPacketTime;
  state.connected = loraConnected;
  return state;
}

static void requireReceiverStateUnchanged(const ReceiverStateSnapshot &state, const char *message) {
  require(std::memcmp(gpsStatus, state.gps, sizeof(gpsStatus)) == 0 &&
          std::memcmp(latitude, state.lat, sizeof(latitude)) == 0 &&
          std::memcmp(longitude, state.lon, sizeof(longitude)) == 0 &&
          std::memcmp(waterStatus, state.status, sizeof(waterStatus)) == 0 &&
          std::memcmp(pumpStatus, state.pump, sizeof(pumpStatus)) == 0 &&
          distanceCM == state.distance && sequenceNumber == state.sequence &&
          lastPacketTime == state.packetTime && loraConnected == state.connected, message);
}

static void testDistanceBoundaryAndAtomicState() {
  char packet[251];
  size_t length = makePacket(packet, "100000", 70, "NOFIX", "-90.000000000000",
                             "180.000000000000", "AMAN", "ON");
  require(processPacket(packet, length), "100000 cm must be accepted");
  require(distanceCM == siaga::MAX_SENSOR_DISTANCE_CM && sequenceNumber == 70 &&
          std::strcmp(gpsStatus, "NOFIX") == 0 && std::strcmp(pumpStatus, "ON") == 0,
          "accepted maximum distance state mismatch");

  ReceiverStateSnapshot state = captureReceiverState();

  length = makePacket(packet, "100001", 71, "FIX", "1.25", "2.50", "BAHAYA", "OFF");
  require(!processPacket(packet, length), "100001 cm must be rejected");
  requireReceiverStateUnchanged(state, "rejected distance changed previously committed sensor state");

  for (const char *status : {"AMAN", "BAHAYA", "WASPADA"}) {
    length = makePacket(packet, "-1", 71, "FIX", "1.25", "2.50", status, "OFF");
    require(!processPacket(packet, length), "DIST=-1 with a non-GANGGUAN status must be rejected");
    requireReceiverStateUnchanged(state, "inconsistent fault reading mutated receiver state");
  }
  length = makePacket(packet, "-1", 72, "FIX", "1.25", "2.50", "GANGGUAN", "OFF");
  require(processPacket(packet, length), "DIST=-1 with GANGGUAN must be accepted");
  require(distanceCM == -1.0f && sequenceNumber == 72 && std::strcmp(waterStatus, "GANGGUAN") == 0,
          "accepted fault reading state mismatch");

  length = makePacketWithSequence(packet, "12.5", "4294967295");
  require(processPacket(packet, length) && sequenceNumber == UINT32_MAX,
          "UINT32_MAX sequence must be accepted on every host");
  state = captureReceiverState();
  length = makePacketWithSequence(packet, "12.5", "4294967296");
  require(!processPacket(packet, length), "sequence above UINT32_MAX must be rejected on every host");
  requireReceiverStateUnchanged(state, "out-of-range sequence mutated receiver state");

  length = makePacket(packet, "12.5", 73, "FIX", "1.25", "2.50", "BAHAYA", "LONG");
  require(!processPacket(packet, length), "field equal to destination capacity must fail preflight");
  requireReceiverStateUnchanged(state, "late field capacity failure partially committed receiver state");

  siaga::PacketFieldSpan gps = {"FIX", 3}, lat = {"0", 1}, lon = {"0", 1};
  siaga::PacketFieldSpan status = {"AMAN", 4}, pump = {"OFF", 3};
  require(packetFieldsFit(gps, lat, lon, status, pump), "valid field lengths failed capacity preflight");
  pump.length = sizeof(pumpStatus);
  require(!packetFieldsFit(gps, lat, lon, status, pump), "capacity preflight accepted field.length == capacity");

  siaga::TelemetrySample sample = {"FIX", "0", "0", 100000.0f, "AMAN", "OFF", 1};
  require(siaga::validSample(sample), "telemetry must accept shared maximum distance");
  sample.distance = 100001.0f;
  require(!siaga::validSample(sample), "telemetry must reject distance above shared maximum");
  sample.distance = -1.0f; sample.status = "AMAN";
  require(!siaga::validSample(sample), "telemetry must reject DIST=-1 with AMAN");
  sample.status = "GANGGUAN";
  require(siaga::validSample(sample), "telemetry must accept DIST=-1 with GANGGUAN");
  std::cerr << "PASS distance/status matrix, uint32 sequence boundary, and atomic field commits\n";
}

static void testQueueResults() {
  char packet[251];
  telemetryPending = false;
  haveSequence = false;
  queuedSequence = 0;
  const size_t length = makePacket(packet, "12.5", 81);
  require(processPacket(packet, length), "valid queue test packet rejected");
  require(queueTelemetry() == siaga::TelemetryQueueResult::QUEUED, "new sample was not queued");
  require(queueTelemetry() == siaga::TelemetryQueueResult::DUPLICATE, "duplicate sample was not identified");
  distanceCM = -1.0f;
  std::strcpy(waterStatus, "AMAN");
  require(queueTelemetry() == siaga::TelemetryQueueResult::INVALID, "invalid sample was not identified");
  std::cerr << "PASS telemetry queue distinguishes queued, duplicate, and invalid samples\n";
}

static void testLcdLineWidths() {
  lcdPresent = true;
  loraConnected = true;
  distanceCM = 100000.0f;
  std::strcpy(waterStatus, "BAHAYA");
  displayWater();
  require(lcd.lines[0] == "Jarak: 100000 cm" && lcd.lines[0].size() == 16,
          "maximum distance LCD line must fit exactly 16 columns");
  distanceCM = 9998.9f;
  displayWater();
  require(lcd.lines[0] == "Jarak: 9998.9 cm" && lcd.lines[0].size() == 16,
          "fractional distance LCD line must fit 16 columns");
  sequenceNumber = UINT32_MAX;
  displaySystem();
  require(lcd.lines[1] == "LoRa #FFFFFFFF" && lcd.lines[1].size() == 14,
          "maximum sequence LCD line must remain legible within 16 columns");
  std::cerr << "PASS LCD distance and full-width sequence text fits 16 columns\n";
}

static void testTerminalHttpResponses() {
  siaga::HttpResponse parser;
  const std::string prefix = "HTTP/1.1 200 OK\r\nContent-Length: 32\r\n\r\n";
  parser.reset(true);
  for (char c : prefix) require(parser.consume(c) == siaga::HttpResponse::MORE, "session ended before nonce");
  for (unsigned i = 0; i < 31; ++i)
    require(parser.consume('a') == siaga::HttpResponse::MORE, "nonce accepted before 32 bytes");
  require(parser.consume('f') == siaga::HttpResponse::ACCEPTED, "32-byte nonce not accepted");
  char savedNonce[33]; std::strcpy(savedNonce, parser.nonce());
  for (const char c : {'a', '0', 'f', '\0'})
    require(parser.consume(c) == siaga::HttpResponse::ACCEPTED, "accepted parser did not remain terminal");
  require(std::strcmp(parser.nonce(), savedNonce) == 0, "terminal parser mutated accepted nonce");

  parser.reset(true);
  for (char c : std::string("HTTP/1.1 200 OK\r\n\r\n")) parser.consume(c);
  require(parser.consume('Z') == siaga::HttpResponse::REJECTED, "invalid nonce character accepted");
  for (char c : std::string(40, 'a'))
    require(parser.consume(c) == siaga::HttpResponse::REJECTED, "rejected parser did not remain terminal");
  require(parser.nonce()[0] == '\0', "rejected parser wrote nonce bytes");

  parser.reset(false);
  const std::string acceptedPost = "HTTP/1.1 204 No Content\r\n\r\n";
  for (size_t i = 0; i + 1 < acceptedPost.size(); ++i)
    require(parser.consume(acceptedPost[i]) == siaga::HttpResponse::MORE, "POST accepted before header terminator");
  require(parser.consume(acceptedPost.back()) == siaga::HttpResponse::ACCEPTED, "204 response not accepted");
  for (char c : acceptedPost) require(parser.consume(c) == siaga::HttpResponse::ACCEPTED, "POST parser not terminal");
  std::cerr << "PASS terminal HTTP response acceptance and rejection\n";
}

static void testAllocationFreeReceiveParserAndGpioOrder() {
  char packet[251];
  const size_t length = makePacket(packet, "12.5", 80);
  (void)strtof("1.0", nullptr); // Warm the platform's floating-point parser before accounting.
  const size_t before = heapAllocations;
  const bool accepted = processPacket(packet, length);
  const size_t after = heapAllocations;
  require(accepted, "span parser rejected valid packet");
  require(after == before, "span parser allocated C++ heap memory");

  fakeEvents.clear();
  fakeRecordEvents = true;
  setup();
  require(fakeEvents.size() >= 2 && fakeEvents[0] == "pin:16:0" && fakeEvents[1] == "mode:16",
          "buzzer LOW must preload GPIO latch before OUTPUT mode");
  std::cerr << "PASS allocation-free packet span parser and GPIO16 output-latch order\n";
}

int main() {
  try {
    testDistanceBoundaryAndAtomicState();
    testQueueResults();
    testLcdLineWidths();
    testTerminalHttpResponses();
    testAllocationFreeReceiveParserAndGpioOrder();
    telemetryClient.abort();
    require(fakePcbs.empty() && !fakePbufs, "safety checks leaked TCP allocations");
    std::cout << "{\"safetyChecksPassed\":5,\"spanParserCppHeapAllocations\":0}\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL safety checks: " << error.what() << '\n';
    return 1;
  }
}
