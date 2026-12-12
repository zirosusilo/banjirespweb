#pragma once

#include <math.h>
#include <stdio.h>
#include <bearssl/bearssl_hmac.h>
#include "telemetry_codec.h"

#if defined(ESP8266)
#include <stdlib_noniso.h>
#include <WString.h>
#define SIAGA_LITERAL(text) F(text)
#else
#define SIAGA_LITERAL(text) text
#endif

namespace siaga {
constexpr float MAX_SENSOR_DISTANCE_CM = 100000.0f;

enum class TelemetryQueueResult : uint8_t { QUEUED, DUPLICATE, INVALID };

struct TelemetrySample {
  const char *gps;
  const char *lat;
  const char *lon;
  float distance;
  const char *status;
  const char *pump;
  uint32_t sequence;
};

inline bool validSample(const TelemetrySample &sample) {
  return (!strcmp(sample.gps, "FIX") || !strcmp(sample.gps, "NOFIX")) &&
    validCoordinate(sample.lat, strlen(sample.lat), 90) &&
    validCoordinate(sample.lon, strlen(sample.lon), 180) &&
    isfinite(sample.distance) && (sample.distance >= 0 || sample.distance == -1) &&
    sample.distance <= MAX_SENSOR_DISTANCE_CM &&
    (sample.distance != -1 || !strcmp(sample.status, "GANGGUAN")) &&
    (!strcmp(sample.status, "AMAN") || !strcmp(sample.status, "WASPADA") ||
     !strcmp(sample.status, "BAHAYA") || !strcmp(sample.status, "GANGGUAN")) &&
    (!strcmp(sample.pump, "ON") || !strcmp(sample.pump, "OFF"));
}

inline bool hexText(const char *text, size_t length) {
  if (strlen(text) != length) return false;
  for (size_t i = 0; i < length; ++i) {
    if (!((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f'))) return false;
  }
  return true;
}

class TelemetrySigner {
public:
  void begin(const char *key) {
    br_hmac_key_init(&key_, &br_sha256_vtable, key, strlen(key));
  }

  void sign(const char *nonce, const char *boot, const char *counter,
            const char *body, size_t length, char (&signature)[65]) const {
    br_hmac_context context;
    br_hmac_init(&context, &key_, 32);
    br_hmac_update(&context, nonce, 32);
    br_hmac_update(&context, "\n", 1);
    br_hmac_update(&context, boot, 16);
    br_hmac_update(&context, "\n", 1);
    br_hmac_update(&context, counter, strlen(counter));
    br_hmac_update(&context, "\n", 1);
    br_hmac_update(&context, body, length);
    unsigned char digest[32];
    br_hmac_out(&context, digest);
    for (size_t i = 0; i < sizeof(digest); ++i) {
      const unsigned high = digest[i] >> 4;
      const unsigned low = digest[i] & 15;
      signature[i * 2] = high < 10 ? '0' + high : 'a' + high - 10;
      signature[i * 2 + 1] = low < 10 ? '0' + low : 'a' + low - 10;
    }
    signature[64] = '\0';
  }

private:
  br_hmac_key_context key_ = {};
};

class TextBuffer {
public:
  TextBuffer(char *buffer, size_t capacity) : buffer_(buffer), capacity_(capacity), good_(capacity != 0) {
    if (capacity) buffer_[0] = '\0';
  }

  TextBuffer &add(const char *text) { return append(text, strlen(text)); }

#if defined(ESP8266)
  TextBuffer &add(const __FlashStringHelper *text) {
    const char *flash = reinterpret_cast<const char *>(text);
    const size_t length = strlen_P(flash);
    if (!fits(length)) return *this;
    memcpy_P(buffer_ + used_, flash, length);
    used_ += length;
    buffer_[used_] = '\0';
    return *this;
  }
#endif

  TextBuffer &add(uint32_t value) {
    char digits[11];
    char *end = digits + sizeof(digits);
    *--end = '\0';
    do { *--end = '0' + value % 10; value /= 10; } while (value);
    return add(end);
  }

  size_t length() const { return good_ ? used_ : 0; }

private:
  bool fits(size_t length) {
    if (!good_ || length >= capacity_ - used_) { good_ = false; return false; }
    return true;
  }
  TextBuffer &append(const char *text, size_t length) {
    if (!fits(length)) return *this;
    memcpy(buffer_ + used_, text, length);
    used_ += length;
    buffer_[used_] = '\0';
    return *this;
  }
  char *buffer_;
  size_t capacity_;
  size_t used_ = 0;
  bool good_;
};

inline size_t buildHttpRequest(char *output, size_t capacity, const char *host,
                               unsigned port, const char *apiKey, const char *nonce,
                               const char *boot, uint32_t counter,
                               const TelemetrySigner &signer, const TelemetrySample &sample) {
  const size_t keyLength = strlen(apiKey);
  if (keyLength < 32 || keyLength > 128) return 0;
  for (size_t i = 0; i < keyLength; ++i) {
    const char c = apiKey[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
  }
  TextBuffer request(output, capacity);
  if (!*nonce) {
    request.add(SIAGA_LITERAL("GET /api/session HTTP/1.1\r\nHost: ")).add(host).add(SIAGA_LITERAL(":"))
      .add(static_cast<uint32_t>(port)).add(SIAGA_LITERAL("\r\nConnection: close\r\nX-API-Key: "))
      .add(apiKey).add(SIAGA_LITERAL("\r\n\r\n"));
  } else {
    if (!hexText(nonce, 32) || !hexText(boot, 16) || !counter || !validSample(sample)) return 0;
    char body[256];
    char distanceText[16];
#if defined(ESP8266)
    dtostrf(sample.distance, 0, 2, distanceText);
#else
    snprintf(distanceText, sizeof(distanceText), "%.2f", static_cast<double>(sample.distance));
#endif
    TextBuffer json(body, sizeof(body));
    json.add(SIAGA_LITERAL("{\"gps\":\"")).add(sample.gps).add(SIAGA_LITERAL("\",\"lat\":\""))
      .add(sample.lat).add(SIAGA_LITERAL("\",\"lon\":\"")).add(sample.lon)
      .add(SIAGA_LITERAL("\",\"dist\":")).add(distanceText).add(SIAGA_LITERAL(",\"status\":\""))
      .add(sample.status).add(SIAGA_LITERAL("\",\"pump\":\"")).add(sample.pump)
      .add(SIAGA_LITERAL("\",\"seq\":")).add(sample.sequence).add(SIAGA_LITERAL(",\"rssi\":0}"));
    if (!json.length()) return 0;
    char counterText[11];
    TextBuffer(counterText, sizeof(counterText)).add(counter);
    char signature[65];
    signer.sign(nonce, boot, counterText, body, json.length(), signature);
    request.add(SIAGA_LITERAL("POST /api/sensor HTTP/1.1\r\nHost: ")).add(host).add(SIAGA_LITERAL(":"))
      .add(static_cast<uint32_t>(port)).add(SIAGA_LITERAL("\r\nConnection: close\r\nX-API-Key: ")).add(apiKey)
      .add(SIAGA_LITERAL("\r\nX-Server-Nonce: ")).add(nonce).add(SIAGA_LITERAL("\r\nX-Device-Boot: ")).add(boot)
      .add(SIAGA_LITERAL("\r\nX-Counter: ")).add(counterText).add(SIAGA_LITERAL("\r\nX-Signature: ")).add(signature)
      .add(SIAGA_LITERAL("\r\nContent-Type: application/json\r\nContent-Length: "))
      .add(static_cast<uint32_t>(json.length())).add(SIAGA_LITERAL("\r\n\r\n")).add(body);
  }
  return request.length();
}
}

#undef SIAGA_LITERAL
