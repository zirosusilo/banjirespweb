#include <SoftwareSerial.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP8266WiFi.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include "packet_crc.h"
#include "telemetry_protocol.h"
#include "secrets.h"
#include "receiver_options.h"

void beginTelemetry();
siaga::TelemetryQueueResult queueTelemetry();
void updateTelemetry();

// =====================================================
// SIAGA-LoRa - RECEIVER NODEMCU ESP8266
// LoRa E200 + LCD I2C + BUZZER
// =====================================================

// ---------------- PIN ----------------
// Nomor GPIO tetap agar alias pin sesuai langsung pada receiver ESP8266.
#define LORA_RX 14
#define LORA_TX 12

#define BUZZER_PIN 16

// ---------------- LCD ----------------
LiquidCrystal_I2C lcd(0x27, 16, 2);
bool lcdPresent = false;

// ---------------- LORA ----------------
SoftwareSerial LoRaSerial(LORA_RX, LORA_TX);

// ---------------- INTERVAL ----------------
const unsigned long LORA_TIMEOUT = 2000;
const unsigned long LCD_INTERVAL = 2000;

// ---------------- DATA ----------------
char gpsStatus[6] = "NOFIX";
char latitude[siaga::MAX_COORDINATE_CHARS + 1] = "0.000000";
char longitude[siaga::MAX_COORDINATE_CHARS + 1] = "0.000000";
static_assert(sizeof(latitude) >= siaga::MAX_COORDINATE_CHARS + 1,
              "Buffer latitude harus memuat koordinat maksimum dan terminator.");
static_assert(sizeof(longitude) >= siaga::MAX_COORDINATE_CHARS + 1,
              "Buffer longitude harus memuat koordinat maksimum dan terminator.");

float distanceCM = -1;

char waterStatus[9] = "MENUNGGU";
char pumpStatus[4] = "OFF";

unsigned long sequenceNumber = 0;

unsigned long lastPacketTime = 0;
unsigned long lastLCDTime = 0;
unsigned long lastBuzzerTime = 0;

bool loraConnected = false;

int lcdPage = 0;
bool buzzerState = false;

// ---------------- BUFFER ----------------
char receivedPacket[251] = {};
size_t receivedPacketLength = 0;

// =====================================================
// CRC16 MODBUS
// =====================================================

// Compatibility overload; normal receive processing uses the allocation-free span overload.
uint16_t calculateCRC16(const String &data) {
  return siaga::crc16(data.c_str(), data.length());
}

uint16_t calculateCRC16(const char *data, size_t length) {
  return siaga::crc16(data, length);
}

// =====================================================
// AMBIL FIELD PAKET
// =====================================================

// Compatibility helper; the allocation-free span parser is used by receiveLoRa().
String getField(const String &packet, const String &key) {
  const char *startField = packet.c_str();
  const size_t keyLength = key.length();
  while (*startField) {
    startField = strstr(startField, key.c_str());
    if (!startField) return "";
    if (startField[keyLength] == '=') break;
    ++startField;
  }
  if (!*startField) return "";

  int start = startField - packet.c_str() + keyLength + 1;

  int end = packet.indexOf(",", start);

  if (end < 0) {
    end = packet.length();
  }

  return packet.substring(start, end);
}

static bool findPacketField(const char *packet, size_t packetLength,
                            const char *key, siaga::PacketFieldSpan &field) {
  const size_t keyLength = strlen(key);
  size_t tokenStart = 0;
  while (tokenStart < packetLength) {
    size_t tokenEnd = tokenStart;
    while (tokenEnd < packetLength && packet[tokenEnd] != ',') ++tokenEnd;
    size_t equals = tokenStart;
    while (equals < tokenEnd && packet[equals] != '=') ++equals;
    if (equals < tokenEnd && equals - tokenStart == keyLength &&
        memcmp(packet + tokenStart, key, keyLength) == 0) {
      field.data = packet + equals + 1;
      field.length = tokenEnd - equals - 1;
      return true;
    }
    if (tokenEnd == packetLength) break;
    tokenStart = tokenEnd + 1;
  }
  return false;
}

static bool fieldEquals(const siaga::PacketFieldSpan &field, const char *value) {
  const size_t length = strlen(value);
  return field.length == length && memcmp(field.data, value, length) == 0;
}

static bool packetFieldFits(const siaga::PacketFieldSpan &field, size_t capacity) {
  return field.length < capacity;
}

static bool copyPacketField(char *target, size_t capacity, const siaga::PacketFieldSpan &field) {
  if (!packetFieldFits(field, capacity)) return false;
  memcpy(target, field.data, field.length);
  target[field.length] = '\0';
  return true;
}

static bool packetFieldsFit(const siaga::PacketFieldSpan &gps, const siaga::PacketFieldSpan &lat,
                            const siaga::PacketFieldSpan &lon, const siaga::PacketFieldSpan &status,
                            const siaga::PacketFieldSpan &pump) {
  return packetFieldFits(gps, sizeof(gpsStatus)) &&
         packetFieldFits(lat, sizeof(latitude)) &&
         packetFieldFits(lon, sizeof(longitude)) &&
         packetFieldFits(status, sizeof(waterStatus)) &&
         packetFieldFits(pump, sizeof(pumpStatus));
}

// =====================================================
// VALIDASI DAN PARSING PAKET
// =====================================================

bool processPacket(const char *packet, size_t packetLength) {
  while (packetLength && (packet[0] == ' ' || packet[0] == '\t' || packet[0] == '\r' || packet[0] == '\n')) {
    ++packet;
    --packetLength;
  }
  while (packetLength && (packet[packetLength - 1] == ' ' || packet[packetLength - 1] == '\t' ||
                          packet[packetLength - 1] == '\r' || packet[packetLength - 1] == '\n')) {
    --packetLength;
  }
  if (!packetLength) return false;

  size_t crcPosition = packetLength;
  for (size_t i = 0; i + 5 <= packetLength; ++i) {
    if (!memcmp(packet + i, ",CRC=", 5)) crcPosition = i;
  }
  if (crcPosition == packetLength) {
    Serial.println(F("Paket tidak memiliki CRC"));
    return false;
  }

  const size_t receivedCrcLength = packetLength - crcPosition - 5;
  if (receivedCrcLength != 4) {
    Serial.println(F("CRC TIDAK COCOK"));
    return false;
  }
  uint16_t calculatedCRC = calculateCRC16(packet, crcPosition);
  char crcText[5];
  sprintf(crcText, "%04X", calculatedCRC);
  for (size_t i = 0; i < 4; ++i) {
    char received = packet[crcPosition + 5 + i];
    if (received >= 'a' && received <= 'f') received -= 'a' - 'A';
    if (received != crcText[i]) {
      Serial.println(F("CRC TIDAK COCOK"));
      return false;
    }
  }

  siaga::PacketFieldSpan gps, lat, lon, dist, status, pump, seq;
  if (!findPacketField(packet, crcPosition, "GPS", gps) || !gps.length ||
      !findPacketField(packet, crcPosition, "LAT", lat) || !lat.length ||
      !findPacketField(packet, crcPosition, "LON", lon) || !lon.length ||
      !findPacketField(packet, crcPosition, "DIST", dist) || !dist.length ||
      !findPacketField(packet, crcPosition, "STATUS", status) || !status.length ||
      !findPacketField(packet, crcPosition, "PUMP", pump) || !pump.length ||
      !findPacketField(packet, crcPosition, "SEQ", seq) || !seq.length) {
    Serial.println(F("FIELD TIDAK LENGKAP"));
    return false;
  }

  if (!packetFieldsFit(gps, lat, lon, status, pump)) return false;

  if ((!fieldEquals(gps, "FIX") && !fieldEquals(gps, "NOFIX")) ||
      !siaga::validCoordinate(lat.data, lat.length, 90) ||
      !siaga::validCoordinate(lon.data, lon.length, 180) ||
      (!fieldEquals(status, "AMAN") && !fieldEquals(status, "WASPADA") &&
       !fieldEquals(status, "BAHAYA") && !fieldEquals(status, "GANGGUAN")) ||
      (!fieldEquals(pump, "ON") && !fieldEquals(pump, "OFF"))) return false;

  char distanceText[32];
  if (dist.length >= sizeof(distanceText)) return false;
  memcpy(distanceText, dist.data, dist.length);
  distanceText[dist.length] = '\0';
  char *endPointer;
  float newDistance = strtof(distanceText, &endPointer);
  if (endPointer == distanceText || *endPointer != '\0' || !isfinite(newDistance) ||
      (newDistance < 0 && newDistance != -1.0f) ||
      newDistance > siaga::MAX_SENSOR_DISTANCE_CM) return false;
  if (newDistance == -1.0f && !fieldEquals(status, "GANGGUAN")) return false;

  if (seq.length > 10) return false;
  char sequenceText[11];
  for (size_t i = 0; i < seq.length; ++i) {
    if (seq.data[i] < '0' || seq.data[i] > '9') return false;
    sequenceText[i] = seq.data[i];
  }
  sequenceText[seq.length] = '\0';
  errno = 0;
  unsigned long newSequence = strtoul(sequenceText, &endPointer, 10);
  if (endPointer == sequenceText || *endPointer != '\0' || errno == ERANGE) return false;
#if ULONG_MAX > UINT32_MAX
  if (newSequence > UINT32_MAX) return false;
#endif

  // Simpan data
  if (!copyPacketField(gpsStatus, sizeof(gpsStatus), gps) ||
      !copyPacketField(latitude, sizeof(latitude), lat) ||
      !copyPacketField(longitude, sizeof(longitude), lon) ||
      !copyPacketField(waterStatus, sizeof(waterStatus), status) ||
      !copyPacketField(pumpStatus, sizeof(pumpStatus), pump)) return false;
  distanceCM = newDistance;
  sequenceNumber = newSequence;

  lastPacketTime = millis();
  loraConnected = true;

  return true;
}

bool processPacket(const String &packet) {
  // Compatibility overload; the allocation-free span parser is used by receiveLoRa().
  return processPacket(packet.c_str(), packet.length());
}

// =====================================================
// TERIMA DATA LORA
// =====================================================

void receiveLoRa() {
  static bool discardPacket = false;
  static uint8_t prefixMatch = 0;
  if (LoRaSerial.overflow()) {
    receivedPacketLength = 0;
    receivedPacket[0] = '\0';
    discardPacket = true;
    prefixMatch = 0;
  }
  // Batas kerja per pemanggilan; sisa byte tetap diproses pada putaran berikutnya.
  for (uint16_t handled = 0; handled < 512 && LoRaSerial.available(); ++handled) {
    char c = LoRaSerial.read();

    if (c == '\n') {
      if (!discardPacket && receivedPacketLength > 0) {
        Serial.println();
        Serial.println(F("DATA DITERIMA:"));

        Serial.println(receivedPacket);

        if (processPacket(receivedPacket, receivedPacketLength)) {
          Serial.println(F("CRC VALID"));
          Serial.println(F("DATA BERHASIL DIPROSES"));
          switch (queueTelemetry()) {
            case siaga::TelemetryQueueResult::QUEUED:
              Serial.println(F("Telemetri masuk antrean"));
              break;
            case siaga::TelemetryQueueResult::DUPLICATE:
              Serial.println(F("Telemetri duplikat; dilewati"));
              break;
            case siaga::TelemetryQueueResult::INVALID:
              Serial.println(F("Telemetri tidak valid; dilewati"));
              break;
          }
        } else {
          Serial.println(F("DATA DITOLAK"));
        }

      }
      receivedPacketLength = 0;
      receivedPacket[0] = '\0';
      discardPacket = false;
      prefixMatch = 0;
    }
    else if (c != '\r') {
      static const char prefix[] = "GPS=";
      prefixMatch = c == prefix[prefixMatch] ? prefixMatch + 1 : c == 'G' ? 1 : 0;
      if (prefixMatch == 4) {
        memcpy(receivedPacket, "GPS=", 5);
        receivedPacketLength = 4;
        discardPacket = false;
        prefixMatch = 0;
        continue;
      }
      if (discardPacket) continue;
      if (receivedPacketLength < sizeof(receivedPacket) - 1) {
        receivedPacket[receivedPacketLength++] = c;
        receivedPacket[receivedPacketLength] = '\0';
      } else {
        receivedPacketLength = 0;
        receivedPacket[0] = '\0';
        discardPacket = true;
        Serial.println(F("PAKET TERLALU PANJANG"));
      }
    }
  }
}

// =====================================================
// STATUS KONEKSI
// =====================================================

void checkLoRa() {
  if (millis() - lastPacketTime > LORA_TIMEOUT) {
    loraConnected = false;
  }
}

// =====================================================
// LCD PAGE 1 - GPS
// =====================================================

void displayGPS() {
  if (!lcdPresent) return;
  lcd.clear();

  lcd.setCursor(0, 0);

  if (strcmp(gpsStatus, "FIX") == 0 && loraConnected) {
    lcd.print(F("GPS: TERHUBUNG"));
  } else {
    lcd.print(F("GPS: NO FIX"));
  }

  lcd.setCursor(0, 1);

  if (strcmp(gpsStatus, "FIX") == 0 && loraConnected) {
    char coordinateSlice[10];
    const size_t sliceLength = strlen(latitude) < sizeof(coordinateSlice) - 1
      ? strlen(latitude) : sizeof(coordinateSlice) - 1;
    memcpy(coordinateSlice, latitude, sliceLength);
    coordinateSlice[sliceLength] = '\0';
    lcd.print(coordinateSlice);
    lcd.print(F(","));
    const size_t longitudeSliceLength = strlen(longitude) < 6 ? strlen(longitude) : 6;
    memcpy(coordinateSlice, longitude, longitudeSliceLength);
    coordinateSlice[longitudeSliceLength] = '\0';
    lcd.print(coordinateSlice);
  } else {
    lcd.print(F("Menunggu GPS..."));
  }
}

// =====================================================
// LCD PAGE 2 - JARAK DAN STATUS
// =====================================================

void displayWater() {
  if (!lcdPresent) return;
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print(F("Jarak: "));

  if (distanceCM >= 0 && loraConnected) {
    if (distanceCM >= 9999.0f) lcd.print(distanceCM, 0);
    else lcd.print(distanceCM, 1);
    lcd.print(F(" cm"));
  } else {
    lcd.print(F("-- cm"));
  }

  lcd.setCursor(0, 1);
  lcd.print(F("Status: "));

  if (loraConnected) {
    lcd.print(waterStatus);
  } else {
    lcd.print(F("LORA PUTUS"));
  }
}

// =====================================================
// LCD PAGE 3 - POMPA DAN LORA
// =====================================================

void displaySystem() {
  if (!lcdPresent) return;
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print(F("Pompa: "));

  if (loraConnected) {
    lcd.print(pumpStatus);
  } else {
    lcd.print(F("--"));
  }

  lcd.setCursor(0, 1);

  if (loraConnected) {
    char sequenceHex[9];
    snprintf(sequenceHex, sizeof(sequenceHex), "%08lX",
             static_cast<unsigned long>(static_cast<uint32_t>(sequenceNumber)));
    lcd.print(F("LoRa #"));
    lcd.print(sequenceHex);
  } else {
    lcd.print(F("LoRa: TERPUTUS"));
  }
}

// =====================================================
// GANTI HALAMAN LCD
// =====================================================

void updateLCD() {
  if (!lcdPresent) return;
  if (millis() - lastLCDTime < LCD_INTERVAL) {
    return;
  }

  lastLCDTime = millis();

  if (!loraConnected) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("LORA TERPUTUS"));

    lcd.setCursor(0, 1);
    lcd.print(F("Menunggu data..."));

    return;
  }

  lcdPage++;

  if (lcdPage > 2) {
    lcdPage = 0;
  }

  if (lcdPage == 0) {
    displayGPS();
  }
  else if (lcdPage == 1) {
    displayWater();
  }
  else {
    displaySystem();
  }
}

// =====================================================
// BUZZER
// =====================================================

void updateBuzzer() {
  if (!loraConnected) {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerState = false;
    return;
  }

  unsigned long interval = 0;

  if (strcmp(waterStatus, "BAHAYA") == 0) {
    interval = 150;
  }
  else if (strcmp(waterStatus, "WASPADA") == 0) {
    interval = 500;
  }
  else {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerState = false;
    return;
  }

  if (millis() - lastBuzzerTime >= interval) {
    lastBuzzerTime = millis();

    buzzerState = !buzzerState;

    digitalWrite(
      BUZZER_PIN,
      buzzerState ? HIGH : LOW
    );
  }
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  // ESP8266 GPIO16 output latch accepts LOW before OUTPUT, preventing a startup HIGH pulse.
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  Serial.begin(115200);
  Serial.print(F("Reset: "));
  Serial.println(ESP.getResetReason());
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);

  LoRaSerial.begin(9600, SWSERIAL_8N1, LORA_RX, LORA_TX, false, 512, 1024);
  Wire.begin(4, 5);
  Wire.beginTransmission(0x27);
  lcdPresent = Wire.endTransmission() == 0;

  if (lcdPresent) {
    lcd.init();
    lcd.backlight();

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("SIAGA-LoRa"));
    lcd.setCursor(0, 1);
    lcd.print(F("Receiver ESP8266"));
  } else {
    Serial.println(F("LCD tidak terdeteksi; receiver tetap berjalan."));
  }

  unsigned long startup = millis();
  while (millis() - startup < 1500) {
    receiveLoRa();
    checkLoRa();
    updateBuzzer();
    delay(1);
  }

  if (lcdPresent) lcd.clear();

  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F(" SIAGA-LoRa RECEIVER"));
  Serial.println(F(" NodeMCU ESP8266"));
  Serial.println(F("================================"));
  Serial.println(F("LoRa UART : 9600"));
  Serial.println(F("Serial    : 115200"));
  Serial.println(F("LCD       : I2C 0x27"));
  Serial.println(F("================================"));

  beginTelemetry();
  lastPacketTime = millis();
  lastLCDTime = millis();
  lastBuzzerTime = millis();
}

// =====================================================
// LOOP
// =====================================================

void loop() {
  receiveLoRa();

  checkLoRa();

  updateLCD();

  receiveLoRa();

  updateBuzzer();

  updateTelemetry();
  delay(1);
}

#include "telemetry.h"
