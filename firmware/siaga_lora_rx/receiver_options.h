#pragma once

// Batas pengiriman berlaku juga untuk retry dan permintaan sesi server.
#ifndef SIAGA_SEND_INTERVAL_MS
#define SIAGA_SEND_INTERVAL_MS 3000
#endif
#ifndef SIAGA_WIFI_STARTUP_MS
#define SIAGA_WIFI_STARTUP_MS 3000
#endif
#ifndef SIAGA_WIFI_TX_POWER_DBM
#define SIAGA_WIFI_TX_POWER_DBM 17.5f
#endif

static_assert(SIAGA_SEND_INTERVAL_MS >= 1000 && SIAGA_SEND_INTERVAL_MS <= 60000,
              "Interval telemetri harus 1000-60000 ms.");
static_assert(SIAGA_WIFI_STARTUP_MS >= 0 && SIAGA_WIFI_STARTUP_MS <= 60000,
              "Waktu startup WiFi harus 0-60000 ms.");
static_assert(SIAGA_WIFI_TX_POWER_DBM >= 0 && SIAGA_WIFI_TX_POWER_DBM <= 20.5f,
              "Daya WiFi harus 0-20.5 dBm.");
