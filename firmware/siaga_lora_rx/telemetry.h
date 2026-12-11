#pragma once

#include <WiFiUdp.h>

// =====================================================
// TELEMETRI WIFI - JARINGAN LOKAL TANPA INTERNET
// =====================================================
// Laptop dan ESP8266 tersambung ke Wi-Fi/hotspot yang sama.
// Server dapat diisi tetap lewat SIAGA_SERVER_HOST atau ditemukan otomatis
// lewat UDP. HTTP dikirim bertahap tanpa menunggu respons secara blocking.

#ifndef SIAGA_WIFI_SSID
#error "SIAGA_WIFI_SSID belum ada. Jalankan npm run setup atau mulai.bat untuk membuat secrets.h."
#endif
#ifndef SIAGA_SERVER_HOST
#define SIAGA_SERVER_HOST ""
#endif

static WiFiClient telemetryClient;
static WiFiUDP discoveryUdp;
static IPAddress serverIp;
static bool serverIpReady = false;
static bool serverIpStatic = false;
static bool discoveryStarted = false;
static bool networkReady = false;
static unsigned long lastDiscoveryAt = 0;
static unsigned long lastWifiTry = 0;
static unsigned long lastWifiLog = 0;
static const unsigned long HTTP_INTERVAL = 1000;
static const unsigned long HTTP_DEADLINE = 1500;
static const unsigned long HTTP_CONNECT_TIMEOUT = 300;
static const char DISCOVERY_PREFIX[] = "SIAGA-DISCOVER:";
static const char DISCOVERY_REPLY[] = "SIAGA-SERVER";

static bool telemetryPending = false;
static bool haveSequence = false;
static unsigned long queuedSequence = 0;
static unsigned long lastHttpAttempt = 0;
static unsigned long httpStarted = 0;
static uint32_t httpCounter = 0;
static String deviceBoot;
static String serverNonce;
static String httpRequest;
static String responseLine;
static String nonceBody;
static size_t writtenBytes = 0;
static size_t responseBytes = 0;
static uint8_t headerMatch = 0;
static int responseCode = 0;
static bool readingHeaders = true;
static bool requestIsSession = false;
enum TelemetryPhase { TELEMETRY_IDLE, TELEMETRY_SEND, TELEMETRY_RESPONSE };
static TelemetryPhase telemetryPhase = TELEMETRY_IDLE;

static String ipText(const IPAddress &address) {
  return String(address[0]) + "." + String(address[1]) + "." +
    String(address[2]) + "." + String(address[3]);
}

static bool parseServerHost() {
  if (strlen(SIAGA_SERVER_HOST) == 0) return false;
  if (serverIp.fromString(SIAGA_SERVER_HOST)) return true;
  Serial.print("SIAGA_SERVER_HOST bukan IPv4, memakai deteksi otomatis: ");
  Serial.println(SIAGA_SERVER_HOST);
  return false;
}

static bool safeCoordinate(const String &text, float maximum) {
  if (!text.length() || text.length() > 20) return false;
  bool dot = false;
  bool digit = false;
  for (unsigned int i = 0; i < text.length(); ++i) {
    char c = text[i];
    if (c >= '0' && c <= '9') digit = true;
    else if (c == '-' && i == 0) continue;
    else if (c == '.' && !dot) dot = true;
    else return false;
  }
  char *end;
  float value = strtof(text.c_str(), &end);
  return digit && *end == '\0' && isfinite(value) && fabs(value) <= maximum;
}

static void startDiscovery() {
  if (discoveryStarted) return;
  discoveryStarted = discoveryUdp.begin(SIAGA_SERVER_PORT) != 0;
  if (discoveryStarted) {
    lastDiscoveryAt = 0;
    Serial.println("Mencari server SIAGA di Wi-Fi lewat UDP...");
  }
}

static void updateDiscovery(unsigned long now) {
  if (!discoveryStarted) startDiscovery();
  if (!discoveryStarted) return;

  while (discoveryUdp.parsePacket()) {
    char reply[24];
    int length = discoveryUdp.read(reply, sizeof(reply) - 1);
    if (length <= 0) continue;
    reply[length] = '\0';
    if (strcmp(reply, DISCOVERY_REPLY) != 0) continue;
    IPAddress remote = discoveryUdp.remoteIP();
    if (remote == IPAddress(0, 0, 0, 0)) continue;
    serverIp = remote;
    serverIpReady = true;
    discoveryUdp.stop();
    discoveryStarted = false;
    lastHttpAttempt = now - HTTP_INTERVAL;
    Serial.print("Server ditemukan: ");
    Serial.println(ipText(serverIp));
    return;
  }

  if (now - lastDiscoveryAt < 3000) return;
  lastDiscoveryAt = now;
  discoveryUdp.beginPacket(IPAddress(255, 255, 255, 255), SIAGA_SERVER_PORT);
  discoveryUdp.write((const uint8_t *)DISCOVERY_PREFIX, strlen(DISCOVERY_PREFIX));
  discoveryUdp.write((const uint8_t *)SIAGA_API_KEY, strlen(SIAGA_API_KEY));
  discoveryUdp.endPacket();
}

void beginTelemetry() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.hostname("siaga-lora-rx");
  WiFi.setAutoReconnect(true);
  WiFi.begin(SIAGA_WIFI_SSID, SIAGA_WIFI_PASSWORD);
  lastWifiTry = millis();
  char boot[17];
  snprintf(boot, sizeof(boot), "%08lx%08lx", (unsigned long)ESP.random(), (unsigned long)ESP.random());
  deviceBoot = boot;
  httpRequest.reserve(1024);
  responseLine.reserve(64);
  nonceBody.reserve(32);
  serverNonce.reserve(32);
  telemetryClient.setTimeout(HTTP_CONNECT_TIMEOUT);
  serverIpStatic = parseServerHost();
  serverIpReady = serverIpStatic;
  Serial.print("WiFi station: menyambung ke ");
  Serial.println(SIAGA_WIFI_SSID);
  if (serverIpStatic) {
    Serial.print("Server tetap: ");
    Serial.println(ipText(serverIp));
  } else {
    Serial.println("Server: deteksi otomatis lewat UDP (atau isi SERVER_HOST di .env)");
  }
}

void queueTelemetry() {
  // Validasi tambahan hanya untuk JSON; logika dan tampilan LoRa tidak diubah.
  if (!isfinite(distanceCM) || distanceCM > 100000 ||
      !safeCoordinate(latitude, 90) || !safeCoordinate(longitude, 180)) return;
  if (haveSequence && queuedSequence == sequenceNumber) return;
  queuedSequence = sequenceNumber;
  haveSequence = true;
  telemetryPending = true;
}

static void finishTelemetry(bool success) {
  telemetryClient.abort();
  if (!success && !requestIsSession && loraConnected) telemetryPending = true;
  telemetryPhase = TELEMETRY_IDLE;
  httpRequest = "";
}

static void buildTelemetryRequest() {
  requestIsSession = serverNonce.length() != 32;
  httpRequest = requestIsSession ? "GET /api/session HTTP/1.1\r\n" : "POST /api/sensor HTTP/1.1\r\n";
  httpRequest += "Host: ";
  httpRequest += ipText(serverIp);
  httpRequest += ":";
  httpRequest += String(SIAGA_SERVER_PORT);
  httpRequest += "\r\nConnection: close\r\nX-API-Key: ";
  httpRequest += SIAGA_API_KEY;
  httpRequest += "\r\n";
  if (!requestIsSession) {
    String body;
    body.reserve(220);
    body = "{\"gps\":\"" + gpsStatus + "\",\"lat\":\"" + latitude + "\",\"lon\":\"" + longitude;
    body += "\",\"dist\":" + String(distanceCM, 2) + ",\"status\":\"" + waterStatus;
    body += "\",\"pump\":\"" + pumpStatus + "\",\"seq\":" + String(sequenceNumber) + ",\"rssi\":0}";
    String counter = String(++httpCounter);
    String signedText = serverNonce + "\n" + deviceBoot + "\n" + counter + "\n" + body;
    String signature = experimental::crypto::SHA256::hmac(signedText, SIAGA_SIGNING_KEY, strlen(SIAGA_SIGNING_KEY), 32);
    signature.toLowerCase();
    httpRequest += "X-Server-Nonce: " + serverNonce + "\r\nX-Device-Boot: " + deviceBoot;
    httpRequest += "\r\nX-Counter: " + counter + "\r\nX-Signature: " + signature;
    httpRequest += "\r\nContent-Type: application/json\r\nContent-Length: " + String(body.length()) + "\r\n\r\n" + body;
    telemetryPending = false;
  } else httpRequest += "\r\n";
  writtenBytes = 0;
  responseBytes = 0;
  responseCode = 0;
  responseLine = "";
  nonceBody = "";
  headerMatch = 0;
  readingHeaders = true;
}

void updateTelemetry() {
  unsigned long now = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (networkReady) {
      networkReady = false;
      if (!serverIpStatic) {
        serverIpReady = false;
        if (discoveryStarted) {
          discoveryUdp.stop();
          discoveryStarted = false;
        }
      }
      Serial.println("WiFi terputus; telemetri menunggu koneksi kembali.");
    }
    if (telemetryPhase != TELEMETRY_IDLE) finishTelemetry(false);
    if (now - lastWifiTry > 20000) {
      lastWifiTry = now;
      WiFi.begin(SIAGA_WIFI_SSID, SIAGA_WIFI_PASSWORD);
    }
    if (now - lastWifiLog > 10000) {
      lastWifiLog = now;
      Serial.println("WiFi: belum tersambung; LoRa dan LCD tetap aktif.");
    }
    return;
  }
  if (!networkReady) {
    networkReady = true;
    Serial.print("WiFi terhubung. IP ESP: ");
    Serial.println(WiFi.localIP());
    if (!serverIpReady) startDiscovery();
  }
  if (!serverIpReady) {
    updateDiscovery(now);
    if (!serverIpReady) return;
  }
  if (telemetryPhase != TELEMETRY_IDLE && now - httpStarted > HTTP_DEADLINE) {
    finishTelemetry(false);
    return;
  }
  if (telemetryPhase == TELEMETRY_IDLE) {
    if (!telemetryPending || !loraConnected || now - lastHttpAttempt < HTTP_INTERVAL ||
        receivedPacket.length() || LoRaSerial.available()) return;
    if (httpCounter == 0xffffffff) {
      char boot[17];
      snprintf(boot, sizeof(boot), "%08lx%08lx", (unsigned long)ESP.random(), (unsigned long)ESP.random());
      deviceBoot = boot;
      httpCounter = 0;
    }
    lastHttpAttempt = now;
    httpStarted = now;
    telemetryClient.setTimeout(HTTP_CONNECT_TIMEOUT);
    if (!telemetryClient.connect(serverIp, SIAGA_SERVER_PORT)) return;
    telemetryClient.setTimeout(500);
    telemetryClient.setNoDelay(true);
    receiveLoRa();
    buildTelemetryRequest();
    telemetryPhase = TELEMETRY_SEND;
    return;
  }
  if (telemetryPhase == TELEMETRY_SEND) {
    if (!telemetryClient.connected()) { finishTelemetry(false); return; }
    int capacity = telemetryClient.availableForWrite();
    if (capacity <= 0) return;
    size_t remaining = httpRequest.length() - writtenBytes;
    size_t chunk = remaining < 256 ? remaining : 256;
    if ((size_t)capacity < chunk) chunk = capacity;
    writtenBytes += telemetryClient.write((const uint8_t *)httpRequest.c_str() + writtenBytes, chunk);
    if (writtenBytes == httpRequest.length()) telemetryPhase = TELEMETRY_RESPONSE;
    return;
  }
  // Maksimal 128 byte per loop sehingga RX LoRa, buzzer, dan LCD tetap dilayani.
  for (uint16_t i = 0; i < 128 && telemetryClient.available(); ++i) {
    char c = telemetryClient.read();
    if (++responseBytes > 4096) { finishTelemetry(false); return; }
    if (!responseCode) {
      if (c == '\n') {
        responseCode = responseLine.substring(9, 12).toInt();
        if (!responseLine.startsWith("HTTP/1.") || responseCode < 100) { finishTelemetry(false); return; }
      } else if (responseLine.length() < 64) responseLine += c;
    }
    if (readingHeaders) {
      const char *end = "\r\n\r\n";
      headerMatch = c == end[headerMatch] ? headerMatch + 1 : c == '\r' ? 1 : 0;
      if (headerMatch == 4) {
        readingHeaders = false;
        if (!requestIsSession) {
          if (responseCode == 409) serverNonce = "";
          bool ok = responseCode == 204;
          if (!ok) Serial.printf("Telemetri HTTP: %d\n", responseCode);
          finishTelemetry(ok);
          return;
        }
        if (responseCode != 200) { finishTelemetry(false); return; }
      }
    } else if (requestIsSession) {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { finishTelemetry(false); return; }
      nonceBody += c;
      if (nonceBody.length() == 32) {
        serverNonce = nonceBody;
        finishTelemetry(true);
        return;
      }
    }
  }
  if (!telemetryClient.connected() && !telemetryClient.available()) finishTelemetry(false);
}
