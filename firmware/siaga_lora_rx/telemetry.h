#pragma once

#include <WiFiUdp.h>
#include "telemetry_tcp.h"
#include "telemetry_protocol.h"
#include "receiver_options.h"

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

static TelemetryTcp telemetryClient;
static WiFiUDP discoveryUdp;
static IPAddress serverIp;
static bool serverIpReady = false;
static bool serverIpStatic = false;
static bool discoveryStarted = false;
static bool networkReady = false;
static bool wifiStarted = false;
static unsigned long telemetryPreparedAt = 0;
static unsigned long lastDiscoveryAt = 0;
static unsigned long lastWifiTry = 0;
static unsigned long lastWifiLog = 0;
static const unsigned long HTTP_INTERVAL = SIAGA_SEND_INTERVAL_MS;
static const unsigned long HTTP_DEADLINE = 500;
static const char DISCOVERY_PREFIX[] = "SIAGA-DISCOVER:";
static const char DISCOVERY_REPLY[] = "SIAGA-SERVER";

static bool telemetryPending = false;
static bool haveSequence = false;
static unsigned long queuedSequence = 0;
static unsigned long lastHttpAttempt = 0;
static unsigned long httpStarted = 0;
static uint32_t httpCounter = 0;
static char deviceBoot[17];
static char serverNonce[33] = {};
static char httpRequest[768];
static size_t requestLength = 0;
static siaga::TelemetrySigner telemetrySigner;
static siaga::HttpResponse httpResponse;
static char queuedGps[6], queuedLatitude[21], queuedLongitude[21], queuedStatus[9], queuedPump[4];
static float queuedDistance;
static size_t writtenBytes = 0;
static uint8_t httpFailures = 0;
static bool requestIsSession = false;
enum TelemetryPhase { TELEMETRY_IDLE, TELEMETRY_CONNECT, TELEMETRY_SEND, TELEMETRY_RESPONSE };
static TelemetryPhase telemetryPhase = TELEMETRY_IDLE;

static_assert(sizeof(queuedGps) == sizeof(gpsStatus), "Buffer GPS antrean harus sesuai buffer receiver.");
static_assert(sizeof(queuedLatitude) == sizeof(latitude) &&
              sizeof(queuedLatitude) == siaga::MAX_COORDINATE_CHARS + 1,
              "Buffer latitude antrean harus mengikuti batas koordinat dan receiver.");
static_assert(sizeof(queuedLongitude) == sizeof(longitude) &&
              sizeof(queuedLongitude) == siaga::MAX_COORDINATE_CHARS + 1,
              "Buffer longitude antrean harus mengikuti batas koordinat dan receiver.");
static_assert(sizeof(queuedStatus) == sizeof(waterStatus), "Buffer status antrean harus sesuai buffer receiver.");
static_assert(sizeof(queuedPump) == sizeof(pumpStatus), "Buffer pompa antrean harus sesuai buffer receiver.");

static bool parseServerHost() {
  if (strlen(SIAGA_SERVER_HOST) == 0) return false;
  if (serverIp.fromString(SIAGA_SERVER_HOST)) return true;
  Serial.print(F("SIAGA_SERVER_HOST bukan IPv4, memakai deteksi otomatis: "));
  Serial.println(SIAGA_SERVER_HOST);
  return false;
}

static void startDiscovery() {
  if (discoveryStarted) return;
  discoveryStarted = discoveryUdp.begin(SIAGA_SERVER_PORT) != 0;
  if (discoveryStarted) {
    lastDiscoveryAt = 0;
    Serial.println(F("Mencari server SIAGA di Wi-Fi lewat UDP..."));
  }
}

static void updateDiscovery(unsigned long now) {
  if (!discoveryStarted) startDiscovery();
  if (!discoveryStarted) return;

  // Batas datagram mencegah klien UDP menyita seluruh putaran penerimaan LoRa.
  for (uint8_t packets = 0; packets < 2 && discoveryUdp.parsePacket(); ++packets) {
    char reply[24];
    int length = discoveryUdp.read(reply, sizeof(reply) - 1);
    if (length <= 0 || discoveryUdp.available()) continue;
    reply[length] = '\0';
    if (strcmp(reply, DISCOVERY_REPLY) != 0) continue;
    IPAddress remote = discoveryUdp.remoteIP();
    if (remote == IPAddress(0, 0, 0, 0)) continue;
    serverIp = remote;
    serverIpReady = true;
    discoveryUdp.stop();
    discoveryStarted = false;
    Serial.print(F("Server ditemukan: "));
    Serial.println(serverIp);
    return;
  }

  if (now - lastDiscoveryAt < 3000) return;
  lastDiscoveryAt = now;
  discoveryUdp.beginPacket(IPAddress(255, 255, 255, 255), SIAGA_SERVER_PORT);
  discoveryUdp.write((const uint8_t *)DISCOVERY_PREFIX, strlen(DISCOVERY_PREFIX));
  discoveryUdp.write((const uint8_t *)SIAGA_API_KEY, strlen(SIAGA_API_KEY));
  discoveryUdp.endPacket();
}

static void startTelemetryWifi(unsigned long now) {
  wifiStarted = true;
  WiFi.mode(WIFI_STA);
  WiFi.hostname("siaga-lora-rx");
  WiFi.setOutputPower(SIAGA_WIFI_TX_POWER_DBM);
  WiFi.setSleepMode(WIFI_MODEM_SLEEP);
  WiFi.setAutoReconnect(false);
  WiFi.begin(SIAGA_WIFI_SSID, SIAGA_WIFI_PASSWORD);
  lastWifiTry = now;
  Serial.print(F("WiFi station: menyambung ke "));
  Serial.println(SIAGA_WIFI_SSID);
}

void beginTelemetry() {
  WiFi.persistent(false);
  telemetryPreparedAt = millis();
  lastHttpAttempt = telemetryPreparedAt - HTTP_INTERVAL;
  snprintf(deviceBoot, sizeof(deviceBoot), "%08lx%08lx", (unsigned long)ESP.random(), (unsigned long)ESP.random());
  telemetrySigner.begin(SIAGA_SIGNING_KEY);
  telemetryClient.setTimeout(500);
  serverIpStatic = parseServerHost();
  serverIpReady = serverIpStatic;
  Serial.print(F("WiFi mulai setelah (ms): "));
  Serial.println(SIAGA_WIFI_STARTUP_MS);
  if (serverIpStatic) {
    Serial.print(F("Server tetap: "));
    Serial.println(serverIp);
  } else {
    Serial.println(F("Server: deteksi otomatis lewat UDP (atau isi SERVER_HOST di .env)"));
  }
  if (SIAGA_WIFI_STARTUP_MS == 0) startTelemetryWifi(telemetryPreparedAt);
}

siaga::TelemetryQueueResult queueTelemetry() {
  // Validasi tambahan hanya untuk JSON; logika dan tampilan LoRa tidak diubah.
  const siaga::TelemetrySample sample = {gpsStatus, latitude, longitude,
    distanceCM, waterStatus, pumpStatus, static_cast<uint32_t>(sequenceNumber)};
  if (!siaga::validSample(sample)) return siaga::TelemetryQueueResult::INVALID;
  if (haveSequence && queuedSequence == sequenceNumber) return siaga::TelemetryQueueResult::DUPLICATE;
  queuedSequence = sequenceNumber;
  strcpy(queuedGps, sample.gps);
  strcpy(queuedLatitude, sample.lat);
  strcpy(queuedLongitude, sample.lon);
  strcpy(queuedStatus, sample.status);
  strcpy(queuedPump, sample.pump);
  queuedDistance = sample.distance;
  haveSequence = true;
  telemetryPending = true;
  return siaga::TelemetryQueueResult::QUEUED;
}

static void finishTelemetry(bool success) {
  telemetryClient.abort();
  if (!success && !requestIsSession && loraConnected) telemetryPending = true;
  if (success) httpFailures = 0;
  else if (++httpFailures >= 3) {
    httpFailures = 0;
    if (!serverIpStatic) {
      serverIpReady = false;
      serverNonce[0] = '\0';
    }
  }
  telemetryPhase = TELEMETRY_IDLE;
  requestLength = 0;
}

static bool buildTelemetryRequest() {
  requestIsSession = !serverNonce[0];
  char host[16];
  snprintf(host, sizeof(host), "%u.%u.%u.%u", serverIp[0], serverIp[1], serverIp[2], serverIp[3]);
  const siaga::TelemetrySample sample = {queuedGps, queuedLatitude, queuedLongitude,
    queuedDistance, queuedStatus, queuedPump, static_cast<uint32_t>(queuedSequence)};
  if (!requestIsSession) ++httpCounter;
  requestLength = siaga::buildHttpRequest(httpRequest, sizeof(httpRequest), host, SIAGA_SERVER_PORT,
    SIAGA_API_KEY, serverNonce, deviceBoot, httpCounter, telemetrySigner, sample);
  if (!requestLength) return false;
  if (!requestIsSession) telemetryPending = false;
  writtenBytes = 0;
  httpResponse.reset(requestIsSession);
  return true;
}

void updateTelemetry() {
  unsigned long now = millis();
  if (!wifiStarted) {
    if (now - telemetryPreparedAt < SIAGA_WIFI_STARTUP_MS) return;
    startTelemetryWifi(now);
  }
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
      Serial.println(F("WiFi terputus; telemetri menunggu koneksi kembali."));
    }
    if (telemetryPhase != TELEMETRY_IDLE) finishTelemetry(false);
    if (now - lastWifiTry >= 30000) {
      lastWifiTry = now;
      WiFi.begin(SIAGA_WIFI_SSID, SIAGA_WIFI_PASSWORD);
    }
    if (now - lastWifiLog > 10000) {
      lastWifiLog = now;
      Serial.println(F("WiFi: belum tersambung; LoRa dan LCD tetap aktif."));
    }
    return;
  }
  if (!networkReady) {
    networkReady = true;
    Serial.print(F("WiFi terhubung. IP ESP: "));
    Serial.println(WiFi.localIP());
    if (!serverIpReady) startDiscovery();
  }
  if (!serverIpReady) {
    updateDiscovery(now);
    if (!serverIpReady) return;
  }
  telemetryClient.poll();
  if (telemetryPhase != TELEMETRY_IDLE && now - httpStarted >= HTTP_DEADLINE) {
    finishTelemetry(false);
    return;
  }
  if (telemetryPhase == TELEMETRY_IDLE) {
    if (!telemetryPending || !loraConnected || now - lastHttpAttempt < HTTP_INTERVAL ||
        receivedPacketLength || LoRaSerial.available()) return;
    if (httpCounter == 0xffffffff) {
      snprintf(deviceBoot, sizeof(deviceBoot), "%08lx%08lx", (unsigned long)ESP.random(), (unsigned long)ESP.random());
      httpCounter = 0;
    }
    lastHttpAttempt = now;
    httpStarted = now;
    requestIsSession = !serverNonce[0];
    if (!telemetryClient.connect(serverIp, SIAGA_SERVER_PORT)) { finishTelemetry(false); return; }
    telemetryPhase = TELEMETRY_CONNECT;
    return;
  }
  if (telemetryPhase == TELEMETRY_CONNECT) {
    if (!telemetryClient.active()) { finishTelemetry(false); return; }
    if (!telemetryClient.connected()) return;
    if (!buildTelemetryRequest()) { finishTelemetry(false); return; }
    telemetryPhase = TELEMETRY_SEND;
    return;
  }
  if (telemetryPhase == TELEMETRY_SEND) {
    if (!telemetryClient.connected()) { finishTelemetry(false); return; }
    size_t remaining = requestLength - writtenBytes;
    size_t chunk = remaining < 256 ? remaining : 256;
    writtenBytes += telemetryClient.write(httpRequest + writtenBytes, chunk);
    if (writtenBytes == requestLength) telemetryPhase = TELEMETRY_RESPONSE;
    return;
  }
  // Maksimal 128 byte per loop sehingga RX LoRa, buzzer, dan LCD tetap dilayani.
  for (uint16_t i = 0; i < 128 && telemetryClient.available(); ++i) {
    const siaga::HttpResponse::Result result = httpResponse.consume(telemetryClient.read());
    if (result == siaga::HttpResponse::MORE) continue;
    if (result == siaga::HttpResponse::ACCEPTED && requestIsSession) strcpy(serverNonce, httpResponse.nonce());
    if (result == siaga::HttpResponse::REJECTED) {
      if (httpResponse.code() == 409) serverNonce[0] = '\0';
      Serial.printf("Telemetri HTTP: %u\n", httpResponse.code());
    }
    finishTelemetry(result == siaga::HttpResponse::ACCEPTED);
    return;
  }
  if (!telemetryClient.connected() && !telemetryClient.available()) finishTelemetry(false);
}
