#include <SoftwareSerial.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP8266WiFi.h>
#include <errno.h>
#include "packet_crc.h"
#include "secrets.h"
#include "receiver_options.h"

void beginTelemetry();
void queueTelemetry();
void updateTelemetry();

// =====================================================
// SIAGA-LoRa - RECEIVER NODEMCU ESP8266
// LoRa E200 + LCD I2C + BUZZER
// =====================================================

// ---------------- PIN ----------------
// Nomor GPIO tetap agar pilihan board tidak menukar alias D0/D1/D2 pada D1 R1.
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
String gpsStatus = "NOFIX";
String latitude = "0.000000";
String longitude = "0.000000";

float distanceCM = -1;

String waterStatus = "MENUNGGU";
String pumpStatus = "OFF";

unsigned long sequenceNumber = 0;

unsigned long lastPacketTime = 0;
unsigned long lastLCDTime = 0;
unsigned long lastBuzzerTime = 0;

bool loraConnected = false;

int lcdPage = 0;
bool buzzerState = false;

// ---------------- BUFFER ----------------
String receivedPacket = "";

// =====================================================
// CRC16 MODBUS
// =====================================================

uint16_t calculateCRC16(const String &data) {
  return siaga::crc16(data.c_str(), data.length());
}

// =====================================================
// AMBIL FIELD PAKET
// =====================================================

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

// =====================================================
// VALIDASI DAN PARSING PAKET
// =====================================================

bool processPacket(String packet) {
  packet.trim();

  if (packet.length() == 0) {
    return false;
  }

  int crcPosition = packet.lastIndexOf(",CRC=");

  if (crcPosition < 0) {
    Serial.println(F("Paket tidak memiliki CRC"));
    return false;
  }

  String dataPart = packet.substring(0, crcPosition);
  String receivedCRC = packet.substring(crcPosition + 5);

  uint16_t calculatedCRC = calculateCRC16(dataPart);
  char crcText[5];

  sprintf(crcText, "%04X", calculatedCRC);

  if (!receivedCRC.equalsIgnoreCase(String(crcText))) {
    Serial.println(F("CRC TIDAK COCOK"));
    return false;
  }

  String gps = getField(dataPart, "GPS");
  String lat = getField(dataPart, "LAT");
  String lon = getField(dataPart, "LON");
  String dist = getField(dataPart, "DIST");
  String status = getField(dataPart, "STATUS");
  String pump = getField(dataPart, "PUMP");
  String seq = getField(dataPart, "SEQ");

  if (gps == "" || lat == "" || lon == "" ||
      dist == "" || status == "" ||
      pump == "" || seq == "") {
    Serial.println(F("FIELD TIDAK LENGKAP"));
    return false;
  }

  if (gps != "FIX" && gps != "NOFIX") {
    return false;
  }

  if (status != "AMAN" &&
      status != "WASPADA" &&
      status != "BAHAYA" &&
      status != "GANGGUAN") {
    return false;
  }

  if (pump != "ON" && pump != "OFF") {
    return false;
  }

  char *endPointer;

  float newDistance = strtof(dist.c_str(), &endPointer);

  if (endPointer == dist.c_str() || *endPointer != '\0' || !isfinite(newDistance)) {
    return false;
  }

  if (newDistance < 0 && newDistance != -1.0) {
    return false;
  }

  if (seq.length() > 10) return false;
  for (unsigned int i = 0; i < seq.length(); ++i) {
    if (seq[i] < '0' || seq[i] > '9') return false;
  }
  errno = 0;
  unsigned long newSequence = strtoul(seq.c_str(), &endPointer, 10);

  if (endPointer == seq.c_str() || *endPointer != '\0' || errno == ERANGE) {
    return false;
  }

  // Simpan data
  gpsStatus = gps;
  latitude = lat;
  longitude = lon;

  distanceCM = newDistance;

  waterStatus = status;
  pumpStatus = pump;

  sequenceNumber = newSequence;

  lastPacketTime = millis();
  loraConnected = true;

  return true;
}

// =====================================================
// TERIMA DATA LORA
// =====================================================

void receiveLoRa() {
  static bool discardPacket = false;
  static uint8_t prefixMatch = 0;
  if (LoRaSerial.overflow()) {
    receivedPacket = "";
    discardPacket = true;
    prefixMatch = 0;
  }
  // Batas kerja per pemanggilan; sisa byte tetap diproses pada putaran berikutnya.
  for (uint16_t handled = 0; handled < 512 && LoRaSerial.available(); ++handled) {
    char c = LoRaSerial.read();

    if (c == '\n') {
      if (!discardPacket && receivedPacket.length() > 0) {
        Serial.println();
        Serial.println(F("DATA DITERIMA:"));

        Serial.println(receivedPacket);

        if (processPacket(receivedPacket)) {
          Serial.println(F("CRC VALID"));
          Serial.println(F("DATA BERHASIL DIPROSES"));
          queueTelemetry();
        } else {
          Serial.println(F("DATA DITOLAK"));
        }

        receivedPacket = "";
      }
      receivedPacket = "";
      discardPacket = false;
      prefixMatch = 0;
    }
    else if (c != '\r') {
      static const char prefix[] = "GPS=";
      prefixMatch = c == prefix[prefixMatch] ? prefixMatch + 1 : c == 'G' ? 1 : 0;
      if (prefixMatch == 4) {
        receivedPacket = "GPS=";
        discardPacket = false;
        prefixMatch = 0;
        continue;
      }
      if (discardPacket) continue;
      if (receivedPacket.length() < 250) {
        receivedPacket += c;
      } else {
        receivedPacket = "";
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

  if (gpsStatus == "FIX" && loraConnected) {
    lcd.print(F("GPS: TERHUBUNG"));
  } else {
    lcd.print(F("GPS: NO FIX"));
  }

  lcd.setCursor(0, 1);

  if (gpsStatus == "FIX" && loraConnected) {
    lcd.print(latitude.substring(0, 9));
    lcd.print(F(","));
    lcd.print(longitude.substring(0, 6));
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
    lcd.print(distanceCM, 1);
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
    lcd.print(F("LoRa: OK #"));
    lcd.print(sequenceNumber);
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

  if (waterStatus == "BAHAYA") {
    interval = 150;
  }
  else if (waterStatus == "WASPADA") {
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
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  Serial.begin(115200);
  Serial.print(F("Reset: "));
  Serial.println(ESP.getResetReason());
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);

  LoRaSerial.begin(9600, SWSERIAL_8N1, LORA_RX, LORA_TX, false, 512, 1024);
  receivedPacket.reserve(250);
  latitude.reserve(20);
  longitude.reserve(20);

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
