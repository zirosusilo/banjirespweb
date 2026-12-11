#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(ESP8266)
#include <pgmspace.h>
#endif

namespace siaga {
struct Crc16Table {
  uint16_t values[256] = {};

  constexpr Crc16Table() {
    for (unsigned i = 0; i < 256; ++i) {
      uint16_t value = i;
      for (unsigned bit = 0; bit < 8; ++bit) {
        value = (value >> 1) ^ ((value & 1) ? 0xA001 : 0);
      }
      values[i] = value;
    }
  }
};

#if defined(ESP8266)
static constexpr Crc16Table CRC16_TABLE PROGMEM;
#else
static constexpr Crc16Table CRC16_TABLE;
#endif

inline uint16_t crc16(const char *data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; ++i) {
    const uint8_t index = crc ^ static_cast<uint8_t>(data[i]);
#if defined(ESP8266)
    crc = (crc >> 8) ^ pgm_read_word(&CRC16_TABLE.values[index]);
#else
    crc = (crc >> 8) ^ CRC16_TABLE.values[index];
#endif
  }
  return crc;
}
}
