#include <SoftwareSerial.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// =====================================================
// SIAGA-LoRa - RECEIVER NODEMCU ESP8266
// LoRa E200 + LCD I2C + BUZZER
// =====================================================

// ---------------- PIN ----------------
#define LORA_RX D5
#define LORA_TX D6

#define BUZZER_PIN D0

// ---------------- LCD ----------------
LiquidCrystal_I2C lcd(0x27, 16, 2);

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
  uint16_t crc = 0xFFFF;

  for (unsigned int i = 0; i < data.length(); i++) {
    crc ^= (uint8_t)data[i];

    for (int j = 0; j < 8; j++) {
      if (crc & 1) {
        crc = (crc >> 1) ^ 0xA001;
      } else {
        crc >>= 1;
      }
    }
  }

  return crc;
}

// =====================================================
// AMBIL FIELD PAKET
// =====================================================

String getField(const String &packet, const String &key) {
  String searchKey = key + "=";

  int start = packet.indexOf(searchKey);

  if (start < 0) {
    return "";
  }

  start += searchKey.length();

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
    Serial.println("Paket tidak memiliki CRC");
    return false;
  }

  String dataPart = packet.substring(0, crcPosition);
  String receivedCRC = packet.substring(crcPosition + 5);

  uint16_t calculatedCRC = calculateCRC16(dataPart);
  char crcText[5];

  sprintf(crcText, "%04X", calculatedCRC);

  if (!receivedCRC.equalsIgnoreCase(String(crcText))) {
    Serial.println("CRC TIDAK COCOK");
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
    Serial.println("FIELD TIDAK LENGKAP");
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

  if (endPointer == dist.c_str() || *endPointer != '\0') {
    return false;
  }

  if (newDistance < 0 && newDistance != -1.0) {
    return false;
  }

  unsigned long newSequence = strtoul(seq.c_str(), &endPointer, 10);

  if (endPointer == seq.c_str() || *endPointer != '\0') {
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
  while (LoRaSerial.available()) {
    char c = LoRaSerial.read();

    if (c == '\n') {
      if (receivedPacket.length() > 0) {
        Serial.println();
        Serial.println("DATA DITERIMA:");

        Serial.println(receivedPacket);

        if (processPacket(receivedPacket)) {
          Serial.println("CRC VALID");
          Serial.println("DATA BERHASIL DIPROSES");
        } else {
          Serial.println("DATA DITOLAK");
        }

        receivedPacket = "";
      }
    }
    else if (c != '\r') {
      if (receivedPacket.length() < 250) {
        receivedPacket += c;
      } else {
        receivedPacket = "";
        Serial.println("PAKET TERLALU PANJANG");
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
  lcd.clear();

  lcd.setCursor(0, 0);

  if (gpsStatus == "FIX" && loraConnected) {
    lcd.print("GPS: TERHUBUNG");
  } else {
    lcd.print("GPS: NO FIX");
  }

  lcd.setCursor(0, 1);

  if (gpsStatus == "FIX" && loraConnected) {
    lcd.print(latitude.substring(0, 9));
    lcd.print(",");
    lcd.print(longitude.substring(0, 6));
  } else {
    lcd.print("Menunggu GPS...");
  }
}

// =====================================================
// LCD PAGE 2 - JARAK DAN STATUS
// =====================================================

void displayWater() {
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("Jarak: ");

  if (distanceCM >= 0 && loraConnected) {
    lcd.print(distanceCM, 1);
    lcd.print(" cm");
  } else {
    lcd.print("-- cm");
  }

  lcd.setCursor(0, 1);
  lcd.print("Status: ");

  if (loraConnected) {
    lcd.print(waterStatus);
  } else {
    lcd.print("LORA PUTUS");
  }
}

// =====================================================
// LCD PAGE 3 - POMPA DAN LORA
// =====================================================

void displaySystem() {
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("Pompa: ");

  if (loraConnected) {
    lcd.print(pumpStatus);
  } else {
    lcd.print("--");
  }

  lcd.setCursor(0, 1);

  if (loraConnected) {
    lcd.print("LoRa: OK #");
    lcd.print(sequenceNumber);
  } else {
    lcd.print("LoRa: TERPUTUS");
  }
}

// =====================================================
// GANTI HALAMAN LCD
// =====================================================

void updateLCD() {
  if (millis() - lastLCDTime < LCD_INTERVAL) {
    return;
  }

  lastLCDTime = millis();

  if (!loraConnected) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("LORA TERPUTUS");

    lcd.setCursor(0, 1);
    lcd.print("Menunggu data...");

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
  Serial.begin(115200);

  LoRaSerial.begin(9600);

  Wire.begin(D2, D1);

  lcd.init();
  lcd.backlight();

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("SIAGA-LoRa");
  lcd.setCursor(0, 1);
  lcd.print("Receiver ESP8266");

  delay(1500);

  lcd.clear();

  Serial.println();
  Serial.println("================================");
  Serial.println(" SIAGA-LoRa RECEIVER");
  Serial.println(" NodeMCU ESP8266");
  Serial.println("================================");
  Serial.println("LoRa UART : 9600");
  Serial.println("Serial    : 115200");
  Serial.println("LCD       : I2C 0x27");
  Serial.println("================================");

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

  updateBuzzer();
}