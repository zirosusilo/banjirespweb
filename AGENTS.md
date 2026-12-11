# AGENTS.md - SIAGA-LoRa Fullstack & Firmware Optimization Specification

## Role & Context
You are an IoT & Fullstack Systems Engineer building the **SIAGA-LoRa** flood early-warning system. The project must be 100% portable across laptops, capable of running completely offline (local network without internet), secure against malicious clients, and lightweight.

## Task 1: Optimize ESP8266 Receiver Firmware (`firmware/siaga_lora_rx/siaga_lora_rx.ino`)
Read the existing ESP8266 receiver sketch and add Wi-Fi + HTTP POST telemetry capabilities with the following strict constraints:
1. **DO NOT REMOVE OR ALTER EXISTING COMMENTS**: Keep every existing section header (`// ====...`), pin comment, and logic comment intact in Indonesian.
2. **PRESERVE ALL EXISTING FUNCTIONALITY**: Keep `calculateCRC16`, `getField`, `processPacket`, `receiveLoRa`, `checkLoRa`, `displayGPS`, `displayWater`, `displaySystem`, `updateLCD`, and `updateBuzzer` working identically.
3. **Network Architecture (Same Wi-Fi/Hotspot, Configurable)**:
   - Configure ESP8266 as a Wi-Fi **station** (`WiFi.mode(WIFI_STA)`) that joins the same Wi-Fi/hotspot as the laptop server using `WIFI_SSID` and `WIFI_PASSWORD` from `.env`/`secrets.h`.
   - Server address is configurable via `SERVER_HOST`; when empty, the ESP discovers the laptop automatically over UDP on the server port. No static IP configuration is required on the laptop.
4. **Non-Blocking & LoRa Buffer Protection**:
   - `SoftwareSerial` on `D5/D6` is sensitive to blocking delays. Send HTTP POST data **only** when a new valid CRC packet is received (or throttled to max 1 request per 1000ms) and set a tight HTTP client timeout (`setTimeout(500)`) so `receiveLoRa()` is never starved.
   - Include `X-API-Key` header in every POST request.
   - Payload JSON format: `{"gps":"FIX","lat":"...","lon":"...","dist":12.5,"status":"AMAN","pump":"OFF","seq":101,"rssi":0}`.

## Task 2: Build Portable Node.js Backend (`server/`)
1. **Tech Stack**: Node.js + Express + `ws` (WebSocket) or Server-Sent Events (SSE). Keep dependencies minimal.
2. **Portability**:
   - Bind server to `0.0.0.0` on port `3000` (configurable via `.env`).
   - Use local file-based persistence (`server/storage/history.json` or `better-sqlite3` / `lowdb`)—no external database server required.
   - Serve `public/` folder statically so frontend and backend run on a single port.
3. **Security & Multi-Client Scalability**:
   - Protect `POST /api/sensor` with `X-API-Key` authentication middleware (`401 Unauthorized` if missing/invalid).
   - Add strict payload validation (verify types and allowed status enums: `AMAN`, `WASPADA`, `BAHAYA`, `GANGGUAN`) and basic rate-limiting per IP to prevent spam.
   - Broadcast incoming valid sensor data immediately via WebSocket/SSE so dozens of viewers (judges/audience on phones) can view real-time updates simultaneously with near-zero CPU overhead.
   - Provide `GET /api/latest` and `GET /api/history` (last 50 records) for initial page load.

## Task 3: Build Real-Time Frontend Dashboard (`public/`)
1. **Tech Stack**: Vanilla HTML5, CSS3, and modular ES6 JavaScript (no heavy build steps like Webpack/Vite required so it remains instantly portable).
2. **Features**:
   - Real-time status banner with color-coded alerts (`AMAN` = Green, `WASPADA` = Amber, `BAHAYA` = Red with optional browser audio alarm toggle).
   - Live metrics cards: Water Distance (`cm`), Pump Status (`ON`/`OFF`), LoRa Connection status + Packet Sequence (`#SEQ`), and GPS Coordinates (`LAT`, `LON`) with interactive map view (gracefully degrade to coordinate display if offline without map tiles).
   - Live rolling chart/table of recent water level readings.
   - Connection indicator showing live WebSocket/SSE status to the Node.js server.

## Execution Order
1. Initialize `package.json` and `.env.example`.
2. Implement `server/` backend with security middleware and local JSON storage.
3. Implement `public/` frontend dashboard.
4. Update `firmware/siaga_lora_rx/siaga_lora_rx.ino` carefully while preserving all original comments and functions.
5. Provide a concise `README.md` explaining how to copy the folder to another laptop and run it in 2 commands.
