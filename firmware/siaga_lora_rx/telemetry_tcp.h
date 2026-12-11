#pragma once

#include <IPAddress.h>

extern "C" {
#include <lwip/tcp.h>
}

class TelemetryTcp {
public:
  TelemetryTcp() = default;
  TelemetryTcp(const TelemetryTcp &) = delete;
  TelemetryTcp &operator=(const TelemetryTcp &) = delete;

  void setTimeout(uint32_t timeout) { timeout_ = timeout; }

  bool connect(IPAddress address, uint16_t port) {
    abort();
    pcb_ = tcp_new();
    if (!pcb_) return false;
    tcp_arg(pcb_, this);
    tcp_err(pcb_, onError);
    tcp_recv(pcb_, onReceive);
    tcp_nagle_disable(pcb_);
    started_ = millis();
    ip_addr_t remote = address;
    if (tcp_connect(pcb_, &remote, port, onConnect) != ERR_OK) {
      abort();
      return false;
    }
    return true;
  }

  bool connected() const { return ready_; }
  bool active() const { return pcb_ != nullptr; }
  size_t available() const { return input_ ? input_->tot_len - offset_ : 0; }

  void poll() {
    if (pcb_ && !ready_ && !eof_ && millis() - started_ >= timeout_) abort();
  }

  size_t write(const char *data, size_t length) {
    if (!ready_ || !pcb_) return 0;
    if (length > tcp_sndbuf(pcb_)) length = tcp_sndbuf(pcb_);
    if (length > 256) length = 256;
    if (!length) return 0;
    const err_t result = tcp_write(pcb_, data, length, TCP_WRITE_FLAG_COPY);
    if (result == ERR_MEM) return 0;
    if (result != ERR_OK) { abort(); return 0; }
    // lwIP mengulang output yang tertunda; tidak menunggu ACK di loop aplikasi.
    tcp_output(pcb_);
    return length;
  }

  char read() {
    while (input_ && input_->len == 0) releaseHead();
    if (!input_) return '\0';
    const char value = static_cast<const char *>(input_->payload)[offset_++];
    if (pcb_) tcp_recved(pcb_, 1);
    if (offset_ == input_->len) {
      releaseHead();
      while (input_ && input_->len == 0) releaseHead();
    }
    return value;
  }

  void abort() {
    if (pcb_) {
      tcp_arg(pcb_, nullptr);
      tcp_err(pcb_, nullptr);
      tcp_recv(pcb_, nullptr);
      tcp_pcb *old = pcb_;
      pcb_ = nullptr;
      tcp_abort(old);
    }
    if (input_) pbuf_free(input_);
    input_ = nullptr;
    offset_ = 0;
    ready_ = false;
    eof_ = false;
  }

private:
  void releaseHead() {
    pbuf *head = input_;
    input_ = head->next;
    if (input_) pbuf_ref(input_);
    pbuf_free(head);
    offset_ = 0;
  }

  static err_t onConnect(void *arg, tcp_pcb *, err_t error) {
    auto *self = static_cast<TelemetryTcp *>(arg);
    if (error != ERR_OK) { self->abort(); return ERR_ABRT; }
    self->ready_ = true;
    return ERR_OK;
  }

  static void onError(void *arg, err_t) {
    auto *self = static_cast<TelemetryTcp *>(arg);
    self->pcb_ = nullptr;
    self->ready_ = false;
    self->eof_ = true;
  }

  static err_t onReceive(void *arg, tcp_pcb *, pbuf *data, err_t error) {
    auto *self = static_cast<TelemetryTcp *>(arg);
    if (!data) {
      self->ready_ = false;
      self->eof_ = true;
      return ERR_OK;
    }
    if (!data->tot_len) { pbuf_free(data); return ERR_OK; }
    if (error != ERR_OK || self->available() + data->tot_len > 1536) {
      pbuf_free(data);
      self->abort();
      return ERR_ABRT;
    }
    if (self->input_) pbuf_cat(self->input_, data);
    else self->input_ = data;
    return ERR_OK;
  }

  tcp_pcb *pcb_ = nullptr;
  pbuf *input_ = nullptr;
  uint16_t offset_ = 0;
  bool ready_ = false;
  bool eof_ = false;
  uint32_t timeout_ = 500;
  uint32_t started_ = 0;
};
