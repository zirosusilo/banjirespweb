#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace siaga {
constexpr size_t MAX_COORDINATE_CHARS = 20;

struct PacketFieldSpan {
  const char *data;
  size_t length;
};

inline bool validCoordinate(const char *text, size_t length, unsigned maximum) {
  if (!length || length > MAX_COORDINATE_CHARS) return false;
  size_t i = text[0] == '-' ? 1 : 0;
  const size_t start = i;
  unsigned whole = 0;
  while (i < length && text[i] >= '0' && text[i] <= '9') {
    whole = whole * 10 + text[i++] - '0';
    if (i - start > 3) return false;
  }
  if (i == start || whole > maximum) return false;
  if (i == length) return true;
  if (text[i++] != '.') return false;
  const size_t decimals = i;
  bool nonzero = false;
  while (i < length) {
    if (text[i] < '0' || text[i] > '9') return false;
    nonzero |= text[i++] != '0';
  }
  return i > decimals && i - decimals <= 12 && (whole < maximum || !nonzero);
}

class HttpResponse {
public:
  enum Result : uint8_t { MORE, ACCEPTED, REJECTED };

  void reset(bool session) {
    *this = HttpResponse();
    session_ = session;
  }

  Result consume(char c) {
    if (finished_) return result_;
    if (++bytes_ > 4096) return finish(REJECTED);
    if (!statusDone_) {
      if (c == '\n') {
        if (lineLength_ < 13 || memcmp(statusLine_, "HTTP/1.", 7) ||
            (statusLine_[7] != '0' && statusLine_[7] != '1') || statusLine_[8] != ' ' ||
            statusLine_[9] < '1' || statusLine_[9] > '5' ||
            statusLine_[10] < '0' || statusLine_[10] > '9' ||
            statusLine_[11] < '0' || statusLine_[11] > '9' || statusLine_[12] != ' ')
          return finish(REJECTED);
        code_ = (statusLine_[9] - '0') * 100 + (statusLine_[10] - '0') * 10 + statusLine_[11] - '0';
        statusDone_ = true;
      } else {
        if (lineLength_ >= 64) return finish(REJECTED);
        if (lineLength_ < sizeof(statusLine_)) statusLine_[lineLength_] = c;
        ++lineLength_;
      }
    }
    if (headers_) {
      static const char delimiter[] = "\r\n\r\n";
      match_ = c == delimiter[match_] ? match_ + 1 : c == '\r' ? 1 : 0;
      if (match_ == 4) {
        headers_ = false;
        if (!statusDone_) return finish(REJECTED);
        if (!session_) return finish(code_ == 204 ? ACCEPTED : REJECTED);
        if (code_ != 200) return finish(REJECTED);
      }
    } else {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return finish(REJECTED);
      if (nonceLength_ >= sizeof(nonce_) - 1) return finish(REJECTED);
      nonce_[nonceLength_++] = c;
      if (nonceLength_ == 32) {
        nonce_[32] = '\0';
        return finish(ACCEPTED);
      }
    }
    return MORE;
  }

  unsigned code() const { return code_; }
  const char *nonce() const { return nonce_; }

private:
  Result finish(Result result) {
    finished_ = true;
    result_ = result;
    return result_;
  }

  char statusLine_[13] = {};
  char nonce_[33] = {};
  uint16_t bytes_ = 0;
  uint16_t code_ = 0;
  uint8_t lineLength_ = 0;
  uint8_t nonceLength_ = 0;
  uint8_t match_ = 0;
  bool statusDone_ = false;
  bool headers_ = true;
  bool session_ = false;
  bool finished_ = false;
  Result result_ = MORE;
};
}
