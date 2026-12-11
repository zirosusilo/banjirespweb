#pragma once
#include <stddef.h>
#include <stdint.h>

typedef int err_t;
enum { ERR_OK = 0, ERR_MEM = -1, ERR_ABRT = -2, ERR_CONN = -3, TCP_WRITE_FLAG_COPY = 1 };
typedef struct { uint32_t addr; } ip_addr_t;
struct pbuf {
  struct pbuf *next;
  void *payload;
  uint16_t len, tot_len, ref;
};
struct tcp_pcb {
  void *argument;
  void (*error)(void *, err_t);
  err_t (*receive)(void *, struct tcp_pcb *, struct pbuf *, err_t);
  err_t (*connect)(void *, struct tcp_pcb *, err_t);
  uint16_t capacity;
};
#ifdef __cplusplus
extern "C" {
#endif
struct tcp_pcb *tcp_new(void);
void tcp_arg(struct tcp_pcb *, void *);
void tcp_err(struct tcp_pcb *, void (*)(void *, err_t));
void tcp_recv(struct tcp_pcb *, err_t (*)(void *, struct tcp_pcb *, struct pbuf *, err_t));
void tcp_nagle_disable(struct tcp_pcb *);
err_t tcp_connect(struct tcp_pcb *, const ip_addr_t *, uint16_t, err_t (*)(void *, struct tcp_pcb *, err_t));
uint16_t tcp_sndbuf(struct tcp_pcb *);
err_t tcp_write(struct tcp_pcb *, const void *, uint16_t, uint8_t);
err_t tcp_output(struct tcp_pcb *);
void tcp_recved(struct tcp_pcb *, uint16_t);
void tcp_abort(struct tcp_pcb *);
void pbuf_ref(struct pbuf *);
uint8_t pbuf_free(struct pbuf *);
void pbuf_cat(struct pbuf *, struct pbuf *);
#ifdef __cplusplus
}
#endif
