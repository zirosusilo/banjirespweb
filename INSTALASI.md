# Panduan instalasi SIAGA-LoRa

Panduan ini memisahkan **pembuatan paket** (perlu internet satu kali) dari **pemasangan dan pemakaian** (dapat sepenuhnya offline). Laptop server dan ESP8266 memakai **Wi-Fi atau hotspot yang sama**. Tidak ada Access Point bawaan ESP8266 dan tidak perlu IP statis.

## A. Membuat paket Windows offline

Lakukan bagian ini di komputer Windows x64 yang mempunyai internet dan Node.js 24 atau lebih baru. Komputer ini boleh berbeda dari laptop operasi.

1. Dapatkan seluruh folder proyek SIAGA-LoRa di komputer tersebut.
2. Buka PowerShell pada folder proyek. Contohnya:

   ```powershell
   Set-Location "$env:USERPROFILE\Downloads\espweb"
   ```

3. Pasang dependensi dan bangun paket:

   ```powershell
   npm install
   npm run package:offline
   ```

4. Tunggu pesan `Paket offline siap`. ZIP yang dihasilkan ada di:
   `dist\SIAGA-LoRa-Windows-x64.zip`.
5. Salin **ZIP itu saja** ke USB. Jangan sertakan `.env`, `firmware\siaga_lora_rx\secrets.h`, atau tangkapan layar yang memuat sandi.

Pembuat paket mengambil runtime Node.js Windows x64 dari situs resmi dan memeriksa checksum SHA-256-nya. Dependensi aplikasi ikut dibundel. Komputer operasi tidak memerlukan Node.js atau koneksi internet.

## B. Memasang aplikasi pada laptop operasi

1. Salin ZIP dari USB ke laptop operasi Windows x64. Buat folder pemasangan, misalnya `C:\SIAGA-LoRa`.
2. Klik kanan ZIP, pilih **Extract All**, dan ekstrak isinya langsung ke `C:\SIAGA-LoRa`. Setelah ekstraksi, pastikan `mulai.bat`, `runtime`, `node_modules`, `server`, dan `public` berada langsung di folder tersebut. Hindari lapisan folder ganda seperti `C:\SIAGA-LoRa\SIAGA-LoRa-Windows-x64\mulai.bat`.
3. Sambungkan laptop ke Wi-Fi atau hotspot yang akan dipakai bersama ESP8266.
4. Jalankan `mulai.bat`. Pada pemakaian pertama, aplikasi membuat `.env` dan menanyakan:
   - nama Wi-Fi/hotspot (**SSID**),
   - sandi Wi-Fi/hotspot,
   - alamat IPv4 laptop (boleh dikosongkan untuk deteksi otomatis).

   `firmware\siaga_lora_rx\secrets.h` dibuat dari jawaban yang sama. Server lalu menampilkan alamat dashboard di jaringan, misalnya `http://192.168.1.10:3000`.
5. Catat alamat tersebut. Jangan arahkan konsol startup ke pengunjung atau proyektor.
6. Tekan `Ctrl+C` bila Anda ingin menyiapkan firmware terlebih dahulu.

> File `.env` dan `secrets.h` berpasangan. Jangan pindahkan atau membuat salinan konfigurasi di antara folder. Menghapus salah satunya dapat membuat receiver dan server memakai kunci atau Wi-Fi yang berbeda.

### Mengganti Wi-Fi/hotspot

1. Hentikan server dengan `Ctrl+C`.
2. Buka `.env` di folder pemasangan menggunakan Notepad. Edit berkas `.env` yang sudah ada, bukan `.env.example`.
3. Ubah baris berikut sesuai jaringan baru:

   ```dotenv
   WIFI_SSID="Nama hotspot baru"
   WIFI_PASSWORD="Sandi hotspot baru"
   SERVER_HOST=
   ```

   `WIFI_SSID` 1–32 karakter. `WIFI_PASSWORD` 8–63 karakter ASCII. Gunakan tanda kutip agar spasi dan `#` terbaca sebagai bagian nilai. `SERVER_HOST` kosong berarti deteksi otomatis; isi dengan IPv4 laptop bila broadcast UDP diblokir jaringan.

4. Simpan `.env` dan jalankan `mulai.bat` lagi. `secrets.h` diperbarui otomatis.
5. Unggah ulang firmware receiver dari folder pemasangan yang sama seperti bagian C. Memulai ulang server saja tidak mengubah Wi-Fi yang dikompilasi ke ESP8266.

## C. Menyiapkan dan mengunggah firmware receiver

Lewati bagian ini selama perangkat belum tersedia. Firmware harus memakai `secrets.h` dari **folder pemasangan yang sama** dengan aplikasi.

1. Pasang atau siapkan Arduino IDE, dukungan board ESP8266, kabel USB data, dan driver USB-serial board.
2. Pastikan Anda memakai receiver NodeMCU ESP8266 yang sesuai dan pustaka `LiquidCrystal_I2C` yang menyediakan metode `init()`.
3. Buka sketch berikut:

   ```text
   C:\SIAGA-LoRa\firmware\siaga_lora_rx\siaga_lora_rx.ino
   ```

   Gunakan **ESP8266 core 3.1.2** dan pustaka **LiquidCrystal I2C 1.1.2** yang sudah diverifikasi kompilasinya. Sketch memakai SoftwareSerial, Wire, Wi-Fi, UDP, lwIP, dan BearSSL dari core, serta semua header lokal: `receiver_options.h`, `packet_crc.h`, `telemetry.h`, `telemetry_codec.h`, `telemetry_protocol.h`, `telemetry_tcp.h`, dan `secrets.h`. Jangan menyalin hanya `.ino`. Target kompilasi adalah board NodeMCU 1.0 / ESP-12E dan cache/IRAM bawaan. Pin tetap memakai GPIO 14 (LoRa RX / D5), 12 (LoRa TX / D6), 16 (buzzer / D0), 4 (SDA / D2), dan 5 (SCL / D1).
4. Pilih board ESP8266 yang sesuai, pilih port COM, lalu tekan **Verify**.
5. Jika kompilasi berhasil, tekan **Upload**.
6. Buka Serial Monitor pada `115200` baud. Saat receiver menyala, periksa pesan:
   - `Reset: ...` dan banner receiver
   - `WiFi mulai setelah (ms): 3000`
   - `WiFi station: menyambung ke ...`
   - `WiFi terhubung. IP ESP: ...`
   - `Server ditemukan: ...` atau `Server tetap: ...`
7. Pastikan transmitter mengirim format paket dan CRC yang dapat diterima receiver. Setelah server aktif dan satu paket CRC-valid diterima, dashboard berubah dari **Menunggu data** menjadi data sensor.

Receiver memakai satu ESP8266; USB laptop memberi daya dan Wi-Fi mengirim pembacaan. Wi-Fi mulai 3 detik setelah persiapan receiver, lalu mengirim paket valid terbaru tiap paling cepat 3 detik. Pada boot tanpa LCD, pesan `LCD tidak terdeteksi; receiver tetap berjalan.` adalah keadaan yang didukung. Log rinci tetap aktif. CRC ringkas dan opsi startup/pengiriman ada pada header di folder sketch.

Kompilasi dan pengujian desktop telah dilakukan tanpa receiver fisik; hasilnya ada di [`firmware/verification/README.md`](firmware/verification/README.md). Batas HTTP 500 ms diperiksa sambil loop tetap berjalan. Buzzer diatur LOW di awal `setup()`; keadaan pin sebelum `setup()` serta kestabilan catu daya tetap bergantung pada rangkaian. Inisialisasi LCD yang terpasang masih memiliki jeda pustaka sekitar satu detik; trafik penuh sejak power-on dapat kehilangan frame awal dan pulih pada paket valid berikutnya. Tampilan pembuka sesudahnya tetap melayani LoRa. Karakter ROM boot pada 74880 baud dapat terlihat acak di monitor 115200; simpan alasan reset yang dicetak sketch bila startup berulang.

Jika upload gagal saat mencoba menyambung: tutup Serial Monitor, periksa port COM dan kabel USB data, lalu lepas LoRa, LCD dan buzzer dari NodeMCU untuk mencoba upload. Tahan FLASH, tekan-lepas RST, mulai upload dengan kecepatan 115200 baud, dan lepas FLASH saat penulisan dimulai. Simpan teks error lengkap bila tetap gagal; kompilasi yang berhasil belum membuktikan board dapat boot atau menerima upload.

## D. Menjalankan jaringan dan dashboard

Ulangi bagian ini setiap kali menjalankan sistem.

1. Nyalakan laptop dan receiver ESP8266, lalu pastikan keduanya tersambung ke Wi-Fi/hotspot yang sama.
2. Jalankan `mulai.bat` dari folder `C:\SIAGA-LoRa`. Jendela server harus tetap terbuka. Konsol menampilkan alamat seperti `http://192.168.1.10:3000`.
3. Di PowerShell **Administrator**, izinkan dashboard dan deteksi server pada firewall:

   ```powershell
   Set-ExecutionPolicy -Scope Process Bypass
   & "C:\SIAGA-LoRa\windows\atur-jaringan.ps1" -InterfaceAlias "Wi-Fi"
   ```

   Jalankan `Get-NetAdapter` untuk melihat nama adapter lain. Skrip hanya membuka **TCP dan UDP port 3000** untuk subnet lokal; IP laptop tetap mengikuti DHCP. Skrip juga memperingatkan bila adapter masih memakai IP manual.

4. Di laptop, buka `http://localhost:3000`. Di ponsel pengunjung/operator yang tersambung ke Wi-Fi/hotspot yang sama, buka alamat IP laptop yang ditampilkan server.
5. Pada setiap browser yang membutuhkan alarm, tekan **Aktifkan suara** satu kali. Gunakan **Uji suara** dan **Bisukan suara** sesuai kebutuhan. Alarm tab browser tidak menggantikan buzzer receiver atau petugas.
6. Jika posisi sensor diketahui, buka **Kalibrasi pengukuran** dan masukkan tinggi sensor dari dasar/titik nol dalam cm. Status bahaya tetap berasal dari pengirim LoRa.
7. Biarkan jendela server terbuka selama pemantauan. Setelah tidak menerima paket selama `STALE_MS` (default **10 detik**), dashboard menandai data sebagai lama dan menampilkan toast. Gunakan `STALE_MS=10000` pada `.env` untuk receiver dengan pengiriman 3 detik, termasuk instalasi lama yang masih menyimpan nilai 2000. Mulai ulang server setelah mengubahnya. Saat paket kembali, dashboard memberi toast pemulihan. Timeout LoRa pada receiver tetap 2 detik.

### Jika dashboard tetap “Menunggu data”

1. Pastikan laptop dan ESP8266 memakai SSID yang sama dan sandi benar.
2. Pastikan `secrets.h` sudah dibuat ulang dari `.env` dan firmware sudah diunggah ulang setelah perubahan Wi-Fi.
3. Lihat Serial Monitor. Jika belum ada `WiFi terhubung`, periksa kekuatan sinyal, nama SSID, dan sandi.
4. Jika Wi-Fi tersambung tetapi server tidak ditemukan, isi `SERVER_HOST` di `.env` dengan IPv4 laptop, jalankan `mulai.bat`, lalu unggah ulang firmware.
5. Pastikan firewall mengizinkan TCP+UDP port 3000 pada jaringan privat/lokal. Jalankan skrip di bagian D.
6. Pastikan transmitter LoRa mengirim dan receiver menerima paket CRC-valid. Telemetri hanya dikirim setelah paket valid diterima.

## E. Menjalankan simulasi demo

1. Tutup atau biarkan jendela server utama tetap berjalan.
2. Dari folder pemasangan, klik dua kali `demo.bat`.
3. Buka `http://localhost:3001`. Banner **DATA SIMULASI** memastikan pembacaan demo tidak disangka sebagai data receiver.
4. Untuk melihat demo di ponsel, buka alamat IP laptop dengan port `3001`, misalnya `http://192.168.1.10:3001`. Demo memakai folder `demo\storage` dan tidak memakai arsip sensor sungguhan.
5. Hentikan server demo dengan `Ctrl+C`.

## F. Log, menghentikan sistem, dan firewall

- Log sensor: `C:\SIAGA-LoRa\server\storage`. Buka bagian **Arsip log harian** di dashboard untuk mengunduh JSONL mentah atau CSV. Log demo tersimpan terpisah di `C:\SIAGA-LoRa\demo\storage`.
- Untuk menghentikan server utama, tekan `Ctrl+C` pada jendela `mulai.bat`. Hindari mematikan laptop ketika proses masih menyimpan log.
- Untuk menghapus aturan firewall setelah acara:

  ```powershell
  Set-ExecutionPolicy -Scope Process Bypass
  & "C:\SIAGA-LoRa\windows\atur-jaringan.ps1" -Pulihkan
  ```

- Matikan receiver dan laptop bila pemantauan selesai. Ganti sandi Wi-Fi/hotspot bila diketahui pengunjung, lalu jalankan `mulai.bat` dan unggah ulang firmware.

## G. Pemeriksaan cepat jika tidak berhasil

| Gejala | Yang perlu diperiksa |
|---|---|
| `mulai.bat` menampilkan dependensi tidak tersedia | ZIP belum diekstrak dengan benar; pastikan `node_modules\express\package.json` dan `runtime\node.exe` ada di dalam folder instalasi. |
| Setup menolak SSID/sandi | SSID 1–32 karakter; sandi 8–63 karakter ASCII. Bungkus spasi dan `#` dengan tanda kutip. |
| Serial Monitor menyebut Wi-Fi gagal | Periksa nama SSID, sandi, jarak ke hotspot, dan band Wi-Fi yang didukung ESP8266. |
| Wi-Fi tersambung tetapi `Server ditemukan` tidak muncul | Matikan isolasi klien/AP isolation pada hotspot, atau isi `SERVER_HOST` dengan IPv4 laptop, jalankan ulang `mulai.bat`, lalu unggah ulang firmware. |
| Dashboard tetap “Menunggu data” | Pastikan paket LoRa CRC-valid diterima, firmware baru sudah diunggah, dan `secrets.h` berasal dari `.env` yang sama. |
| Ponsel tidak membuka dashboard | Pastikan server berjalan, ponsel memakai Wi-Fi/hotspot yang sama, alamat IP benar, dan firewall TCP+UDP port 3000 terbuka. |
| Server menjawab `401` | Firmware dan server memakai kunci berbeda. Gunakan `.env` serta `secrets.h` dari satu folder, lalu unggah ulang receiver. |
| Toast menyatakan data terhenti | Periksa receiver, catu daya dan antena transmitter/receiver, format paket, serta nilai `STALE_MS`. |
| Pembacaan air ditampilkan sebagai `—` | Jarak melampaui acuan kalibrasi, atau sensor mengirim nilai invalid. Periksa posisi pemasangan dan nilai mentah. |

## Catatan keamanan

`.env` menyimpan `API_KEY`, `SIGNING_KEY`, `WIFI_SSID`, `WIFI_PASSWORD`, dan `SERVER_HOST`; jangan kirim atau tayangkan berkas itu. Saat Wi-Fi berubah, ubah `.env`, jalankan `mulai.bat` untuk menyinkronkan `secrets.h`, lalu unggah firmware baru. Dashboard ditujukan bagi klien yang sudah tersambung ke jaringan privat. HTTP lokal tidak mengenkripsi data dari ujung ke ujung; gunakan gateway TLS yang dikelola dan diuji bila kerahasiaan dari klien Wi-Fi lain diperlukan.
