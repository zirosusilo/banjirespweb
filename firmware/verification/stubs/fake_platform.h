#pragma once

// Model desktop: waktu, GPIO, dan lwIP dikendalikan oleh pengujian.
// Model ini tidak meniru interupsi atau karakteristik listrik perangkat.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "lwip/tcp.h"

using std::isfinite;
#define F(text) text
enum { D0 = 16, D1 = 5, D2 = 4, D5 = 14, D6 = 12, LOW = 0, HIGH = 1, OUTPUT = 1,
       SWSERIAL_8N1 = 3, WIFI_OFF = 0, WIFI_STA = 1, WIFI_MODEM_SLEEP = 1, WL_CONNECTED = 3 };
inline uint32_t fakeNow = 0;
inline std::vector<std::string> fakeEvents;
inline bool fakeRecordEvents = true;
inline std::function<void()> fakeTimeHook;
inline int fakePins[17] = {};
inline void fakeEvent(const std::string &event) {
  if (fakeRecordEvents && fakeEvents.size() < 8192) fakeEvents.push_back(event);
}
inline void fakeAdvance(uint32_t amount) {
  while (amount--) { ++fakeNow; if (fakeTimeHook) fakeTimeHook(); }
}
inline uint32_t millis() { return fakeNow; }
inline void yield() { fakeAdvance(1); }
inline void delay(unsigned long amount) { fakeAdvance(amount); }
inline void pinMode(int pin, int) { fakeEvent("mode:" + std::to_string(pin)); }
inline void digitalWrite(int pin, int value) {
  fakePins[pin] = value;
  fakeEvent("pin:" + std::to_string(pin) + ":" + std::to_string(value));
}

class String {
public:
  String() = default;
  String(const char *text) : value_(text ? text : "") {}
  String(std::string text) : value_(std::move(text)) {}
  unsigned length() const { return static_cast<unsigned>(value_.size()); }
  const char *c_str() const { return value_.c_str(); }
  char operator[](unsigned i) const { return value_.at(i); }
  bool reserve(unsigned length) { value_.reserve(length); return true; }
  String &operator+=(char c) { value_ += c; return *this; }
  String operator+(const char *right) const { return value_ + right; }
  bool operator==(const char *right) const { return value_ == right; }
  bool operator!=(const char *right) const { return value_ != right; }
  void trim() {
    auto begin = value_.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) value_.clear();
    else value_ = value_.substr(begin, value_.find_last_not_of(" \t\r\n") - begin + 1);
  }
  int indexOf(const char *text, unsigned start = 0) const {
    auto at = value_.find(text, start);
    return at == std::string::npos ? -1 : static_cast<int>(at);
  }
  int indexOf(const String &text, unsigned start = 0) const { return indexOf(text.c_str(), start); }
  int lastIndexOf(const char *text) const {
    auto at = value_.rfind(text);
    return at == std::string::npos ? -1 : static_cast<int>(at);
  }
  String substring(unsigned begin, unsigned end = UINT32_MAX) const {
    if (begin > value_.size()) return "";
    end = std::min(end, length());
    if (end < begin) std::swap(begin, end);
    return value_.substr(begin, end - begin);
  }
  bool equalsIgnoreCase(const String &right) const {
    if (length() != right.length()) return false;
    for (unsigned i = 0; i < length(); ++i) {
      if (std::tolower(static_cast<unsigned char>(value_[i])) !=
          std::tolower(static_cast<unsigned char>(right[i]))) return false;
    }
    return true;
  }
private:
  std::string value_;
};

class IPAddress {
public:
  IPAddress(unsigned a = 0, unsigned b = 0, unsigned c = 0, unsigned d = 0)
    : address_{a | (b << 8) | (c << 16) | (d << 24)} {}
  bool fromString(const char *text) {
    unsigned a, b, c, d; char extra;
    if (std::sscanf(text, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4 ||
        a > 255 || b > 255 || c > 255 || d > 255) return false;
    *this = IPAddress(a, b, c, d); return true;
  }
  unsigned operator[](unsigned index) const { return (address_.addr >> (index * 8)) & 255; }
  bool operator==(const IPAddress &right) const { return address_.addr == right.address_.addr; }
  operator ip_addr_t() const { return address_; }
private:
  ip_addr_t address_;
};

struct FakeSerial {
  unsigned baud = 115200;
  size_t totalBytes = 0;
  size_t validPacketLogs = 0, badCrcLogs = 0;
  bool chargeWireTime = false;
  uint64_t fractionalBits = 0;
  std::string output;
  void begin(unsigned nextBaud) { baud = nextBaud; fakeEvent("serial"); }
  void capture(const std::string &text) {
    if (text == "CRC VALID") ++validPacketLogs;
    if (text == "CRC TIDAK COCOK") ++badCrcLogs;
    totalBytes += text.size();
    if (output.size() < 65536) output.append(text, 0, 65536 - output.size());
    if (chargeWireTime) {
      fractionalBits += text.size() * 10000;
      const uint32_t milliseconds = fractionalBits / baud;
      fractionalBits %= baud;
      fakeAdvance(milliseconds);
    }
  }
  template<class T> void print(const T &value) { std::ostringstream out; out << value; capture(out.str()); }
  void print(const String &value) { capture(value.c_str()); }
  void print(const IPAddress &value) {
    capture(std::to_string(value[0]) + "." + std::to_string(value[1]) + "." +
      std::to_string(value[2]) + "." + std::to_string(value[3]));
  }
  template<class T> void println(const T &value) { print(value); println(); }
  void println() { capture("\r\n"); }
  void printf(const char *format, ...) {
    char text[512]; va_list args; va_start(args, format);
    int count = std::vsnprintf(text, sizeof(text), format, args); va_end(args);
    if (count > 0) capture(std::string(text, std::min(static_cast<size_t>(count), sizeof(text) - 1)));
  }
};
inline FakeSerial Serial;
class SoftwareSerial {
public:
  SoftwareSerial(int, int) {}
  template<class... T> void begin(T...) { started = true; fakeEvent("lora"); }
  bool overflow() { bool result = overrun; overrun = false; return result; }
  int available() const { return static_cast<int>(bytes.size()); }
  char read() { char c = bytes.front(); bytes.pop_front(); ++readBytes; return c; }
  void feed(const std::string &text) {
    for (char c : text) {
      if (bytes.size() >= capacity) { overrun = true; ++droppedBytes; }
      else bytes.push_back(c);
    }
    highWater = std::max(highWater, bytes.size());
  }
  std::deque<char> bytes;
  size_t capacity = 512, highWater = 0, droppedBytes = 0, readBytes = 0;
  bool overrun = false;
  bool started = false;
};
struct FakeWire {
  bool present = true;
  int probes = 0;
  void begin(int, int) {}
  void beginTransmission(int) { ++probes; }
  int endTransmission() { return present ? 0 : 2; }
};
inline FakeWire Wire;
class LiquidCrystal_I2C {
public:
  LiquidCrystal_I2C(int, int, int) {}
  void init() { fakeEvent("lcd"); ++initializations; fakeAdvance(initDelay); }
  void backlight() {}
  void clear() { row = 0; lines[0].clear(); lines[1].clear(); }
  void setCursor(int, int nextRow) { row = nextRow; }
  void print(const char *value) { lines[row] += value; }
  void print(const String &value) { print(value.c_str()); }
  void print(unsigned long value) { lines[row] += std::to_string(value); }
  void print(float value, int precision) {
    char text[32]; std::snprintf(text, sizeof(text), "%.*f", precision, static_cast<double>(value)); print(text);
  }
  std::string lines[2];
  int row = 0;
  unsigned initializations = 0, initDelay = 0;
};
struct FakeWifi {
  int state = WL_CONNECTED;
  int wifiMode = WIFI_OFF, sleepMode = -1;
  float outputPower = -1;
  bool persistence = false, automaticReconnect = true;
  std::vector<uint32_t> begins;
  void persistent(bool enabled) { persistence = enabled; }
  void mode(int mode) { wifiMode = mode; if (mode == WIFI_OFF) state = 0; }
  void hostname(const char *) {}
  void setAutoReconnect(bool enabled) { automaticReconnect = enabled; }
  void setOutputPower(float value) { outputPower = value; }
  bool setSleepMode(int mode) { sleepMode = mode; return true; }
  void begin(const char *, const char *) { begins.push_back(fakeNow); }
  int status() const { return state; }
  IPAddress localIP() const { return IPAddress(192, 168, 1, 20); }
};
inline FakeWifi WiFi;
struct FakeEsp {
  uint32_t random() { return ++next * 2654435761u; }
  String getResetReason() { return "Power on (desktop model)"; }
  uint32_t next = 0;
};
inline FakeEsp ESP;
class WiFiUDP {
public:
  int begin(unsigned) { return 1; }
  void stop() { packets.clear(); current.clear(); }
  int parsePacket() {
    current.clear();
    if (packets.empty()) return 0;
    current = packets.front(); packets.pop_front(); return static_cast<int>(current.size());
  }
  int read(char *buffer, size_t count) {
    count = std::min(count, current.size());
    std::memcpy(buffer, current.data(), count); current.erase(0, count); return static_cast<int>(count);
  }
  int available() const { return static_cast<int>(current.size()); }
  IPAddress remoteIP() const { return IPAddress(192, 168, 1, 10); }
  void beginPacket(IPAddress, unsigned) {}
  void write(const uint8_t *, size_t) {}
  void endPacket() { ++sentPackets; }
  std::deque<std::string> packets;
  std::string current;
  unsigned sentPackets = 0;
};

inline std::vector<tcp_pcb *> fakePcbs;
inline size_t fakePbufs = 0;
inline size_t fakeAcknowledged = 0;
inline std::string fakeWritten;
inline err_t fakeConnectResult = ERR_OK;
inline err_t fakeWriteResult = ERR_OK;
inline bool fakeAllocationFailure = false;
inline std::vector<uint32_t> fakeConnectTimes;
extern "C" {
inline tcp_pcb *tcp_new() {
  if (fakeAllocationFailure) return nullptr;
  auto *pcb = new tcp_pcb{}; pcb->capacity = 2048; fakePcbs.push_back(pcb); return pcb;
}
inline void tcp_arg(tcp_pcb *pcb, void *arg) { pcb->argument = arg; }
inline void tcp_err(tcp_pcb *pcb, void (*callback)(void *, err_t)) { pcb->error = callback; }
inline void tcp_recv(tcp_pcb *pcb, err_t (*callback)(void *, tcp_pcb *, pbuf *, err_t)) { pcb->receive = callback; }
inline void tcp_nagle_disable(tcp_pcb *) {}
inline err_t tcp_connect(tcp_pcb *pcb, const ip_addr_t *, uint16_t, err_t (*callback)(void *, tcp_pcb *, err_t)) {
  fakeConnectTimes.push_back(fakeNow);
  pcb->connect = callback; return fakeConnectResult;
}
inline uint16_t tcp_sndbuf(tcp_pcb *pcb) { return pcb->capacity; }
inline err_t tcp_write(tcp_pcb *, const void *data, uint16_t length, uint8_t) {
  if (fakeWriteResult == ERR_OK) fakeWritten.append(static_cast<const char *>(data), length);
  return fakeWriteResult;
}
inline err_t tcp_output(tcp_pcb *) { return ERR_OK; }
inline void tcp_recved(tcp_pcb *, uint16_t length) { fakeAcknowledged += length; }
inline void tcp_abort(tcp_pcb *pcb) {
  fakePcbs.erase(std::find(fakePcbs.begin(), fakePcbs.end(), pcb)); delete pcb;
}
inline void pbuf_ref(pbuf *buffer) { ++buffer->ref; }
inline uint8_t pbuf_free(pbuf *buffer) {
  uint8_t freed = 0;
  while (buffer && --buffer->ref == 0) {
    auto *next = buffer->next;
    delete[] static_cast<char *>(buffer->payload); delete buffer; --fakePbufs; ++freed; buffer = next;
  }
  return freed;
}
inline void pbuf_cat(pbuf *head, pbuf *tail) {
  for (;;) {
    head->tot_len += tail->tot_len;
    if (!head->next) { head->next = tail; return; }
    head = head->next;
  }
}
}
inline pbuf *fakeBuffer(const std::string &text) {
  auto *payload = new char[text.size()]; std::memcpy(payload, text.data(), text.size());
  ++fakePbufs;
  return new pbuf{nullptr, payload, static_cast<uint16_t>(text.size()), static_cast<uint16_t>(text.size()), 1};
}
inline void fakeConnected() {
  auto *pcb = fakePcbs.back(); pcb->connect(pcb->argument, pcb, ERR_OK);
}
inline void fakeReceive(const std::string &text) {
  auto *pcb = fakePcbs.back(); pcb->receive(pcb->argument, pcb, fakeBuffer(text), ERR_OK);
}
