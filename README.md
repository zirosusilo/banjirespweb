# SIAGA-LoRa

Dashboard peringatan banjir lokal berbahasa Indonesia untuk ESP8266. Server, tampilan, demo, grafik, suara, dan log berjalan tanpa layanan cloud atau internet. Internet hanya diperlukan **di komputer pembuat paket offline**, untuk mengambil Node.js resmi beserta checksum SHA-256 dan mengunduh Express saat mempersiapkan aplikasi.

**Untuk instruksi instalasi langkah demi langkah, lihat [`INSTALASI.md`](INSTALASI.md).** Panduan tersebut mencakup pembuatan ZIP offline, instalasi laptop tanpa internet, koneksi Wi-Fi/hotspot bersama, pengunggahan firmware, demo, log, serta pemecahan masalah.

## Menjalankan di Windows x64 — dua perintah

Di komputer persiapan yang terhubung internet, pasang dependensi dan buat paket mandiri:

```powershell
npm install
npm run package:offline
```

File siap pindah berada di `dist\SIAGA-LoRa-Windows-x64.zip`. Salin satu ZIP tersebut melalui USB; ekstrak, lalu mulai:

```powershell
Expand-Archive .\SIAGA-LoRa-Windows-x64.zip .\SIAGA-LoRa
& .\SIAGA-LoRa\mulai.bat
```

Saat pertama dijalankan, `mulai.bat` membuat kunci API dan tanda tangan sensor secara acak, lalu menanyakan nama serta sandi Wi-Fi/hotspot yang dipakai bersama oleh laptop dan ESP8266. `.env` serta `firmware\siaga_lora_rx\secrets.h` tersimpan hanya di komputer tujuan dan tidak dimasukkan ke ZIP. Alamat dashboard di jaringan ditampilkan di konsol operator saat startup. Jaga konsol startup agar tidak terlihat oleh tamu. Kunci pada firmware dibuat dari konfigurasi `.env` yang sama.

Untuk menguji langsung dari folder sumber yang membutuhkan konfigurasi: jalankan `npm install`, `npm run setup`, lalu `npm start`. Untuk komputer yang sengaja tidak mendapatkan Node.js atau internet, gunakan ZIP mandiri di atas. Simpan ZIP, salinan cadangan dan sandinya secara pribadi.

## Wi-Fi/hotspot bersama

Laptop server dan ESP8266 harus tersambung ke **jaringan Wi-Fi atau hotspot yang sama**. Tidak ada Access Point bawaan ESP8266 dan tidak perlu mengatur IP statis.

1. Isi `.env` pada laptop:

   ```dotenv
   WIFI_SSID="Nama hotspot/Wi-Fi"
   WIFI_PASSWORD="Sandi hotspot/Wi-Fi"
   SERVER_HOST=
   ```

   `SERVER_HOST` boleh dikosongkan. ESP8266 akan menemukan alamat laptop secara otomatis lewat UDP pada port yang sama. Jika deteksi otomatis tidak tersedia di jaringan Anda, isi dengan alamat IPv4 laptop, misalnya `SERVER_HOST=192.168.1.10`.

2. Jalankan `mulai.bat`. Pada instalasi lama yang belum memiliki `WIFI_SSID`, skrip akan menanyakan SSID, sandi, dan alamat server sekali, lalu memperbarui `.env` serta `firmware\siaga_lora_rx\secrets.h`. Unggah ulang firmware setelah nilai Wi-Fi berubah.

3. Di PowerShell **Administrator**, izinkan port dashboard pada firewall untuk subnet lokal:

   ```powershell
   Set-ExecutionPolicy -Scope Process Bypass
   .\windows\atur-jaringan.ps1 -InterfaceAlias "Wi-Fi"
   ```

   Lihat `Get-NetAdapter` untuk nama adapter lain. Skrip menampilkan alamat dashboard, misalnya `http://192.168.1.10:3000`. Untuk menghapus aturan, tambahkan `-Pulihkan`.

4. Sambungkan ponsel pengunjung ke Wi-Fi/hotspot yang sama, lalu buka alamat dashboard yang ditampilkan server. Jumlah penonton mengikuti batas `MAX_VIEWERS` dan kemampuan jaringan.

Pastikan laptop aktif, tersambung ke Wi-Fi yang sama, dan `mulai.bat` masih berjalan. Status hidup dashboard merujuk pada pembaruan melalui server laptop, sedangkan status LoRa merujuk pada paket terbaru receiver. Data lama tetap kelihatan dengan tanda **DATA TERAKHIR**, waktu, pemberitahuan dan toast saat paket berhenti, lalu toast pemulihan saat paket kembali.

## Demo yang tidak mencampur data nyata

Klik dua kali `demo.bat`, atau jalankan `npm run demo`; demo memakai port `3001`, server dan folder `demo\storage\` terpisah. Banner **DATA SIMULASI** selalu tampil. Panel hanya dapat dikendalikan dari laptop lokal; dashboard pada HP dapat melihat data demonstrasi, tetapi tidak mengubahnya. Tombol demo menyediakan siklus otomatis, AMAN, SIAGA, BAHAYA, gangguan dan putusnya data. Tidak perlu menyalakan receiver.

## Pembacaan, suara dan kalibrasi

- Status aktual berasal dari perangkat: `AMAN` (hijau), `WASPADA` ditampilkan sebagai **SIAGA** (kuning), `BAHAYA` (merah) dan `GANGGUAN`.
- Alarm pola siaga dan bahaya menggunakan suara sintetis lokal tanpa rekaman atau layanan luar. Tekan **Aktifkan suara** sekali pada setiap browser agar browser mengizinkan audio. **Uji suara** memeriksa speaker; **Bisukan suara** menghentikan alarm pada browser tersebut. Alarm peramban bukan pengganti buzzer fisik maupun sistem peringatan resmi. Pertahankan tab dashboard terbuka.
- Sebelum titik acuan disetel, dashboard menunjukkan **Jarak sensor**. Buka **Kalibrasi pengukuran** dan isi tinggi sensor dari dasar atau titik nol dalam cm untuk menampilkan tinggi air dari rumus `tinggi acuan − DIST`. Kalibrasi browser tersimpan pada perangkat operator itu. Operator dapat mengatur kalibrasi tetap bersama melalui `SENSOR_HEIGHT_CM` pada `.env`, kemudian memulai ulang server. Sesuaikan dengan posisi pemasangan nyata sebelum mengandalkannya.
- Status alarm ditetapkan pengirim LoRa; **kalibrasi tampilan tidak mengubah ambang status perangkat**. Ambang tidak ditebak. Pembacaan di luar acuan diberi tanda `—`; periksa posisi sensor dan kalibrasi. Nilai sensor mentah tetap ada pada berkas JSONL. Koordinat tampil tanpa internet; tautan peta memerlukan koneksi internet.
- Bila kiriman receiver tidak masuk lagi, server menggunakan batas **10 detik** untuk memberi tahu dashboard. Nilai `STALE_MS=10000` memberi ruang untuk pengiriman tiap 3 detik dan pembaruan sesi setelah server dimulai ulang. Pada instalasi lama, periksa `.env` karena setup mempertahankan nilai yang sudah ada. Perubahan diterapkan setelah server dimulai ulang. Timeout LoRa pada LCD/buzzer receiver tetap 2 detik.

## Log dan data lokal

Log append-only berada di `server\storage\YYYY-MM-DD-NNN.jsonl`: waktu laptop menerima paket, status, koordinat, jarak mentah, pompa dan nomor paket. Berkas hari baru dibuat otomatis; tiap bagian dibatasi sekitar 8 MB. Penyimpanan default **30 hari** dan dipangkas otomatis. Atur `LOG_RETENTION_DAYS` (1–365) pada `.env` untuk mengubahnya. Daftar Arsip mengunduh JSONL mentah atau CSV yang dapat dibuka di Excel. Tombol ekspor lain mengunduh 50 paket terakhir.

Sebaiknya atur waktu Windows sebelum acara. Waktu log ISO berasal dari jam sistem server dan ditulis dalam UTC; tanggal pada nama log juga memakai UTC. Jika ruang disk habis, dashboard memperingatkan kegagalan simpan dan menolak kiriman berikutnya agar data tidak dianggap sudah tersimpan. Jangan hapus atau sunting log aktif saat server berjalan.

## Menyiapkan ESP8266 saat perangkat tersedia

Receiver berada di `firmware\siaga_lora_rx\siaga_lora_rx.ino`. Jalankan `mulai.bat` sekali untuk membuat `firmware\siaga_lora_rx\secrets.h` dari `.env` **sebelum** mengunggah sketch. Jangan salin sketch ke folder publik dan jangan masukkan `secrets.h` ke paket, tangkapan layar atau repositori. Hapus `.env` dan `secrets.h` sebelum membagikan folder sumber. Pembuat paket offline secara sengaja mengeluarkan keduanya.

Sketch memakai **satu ESP8266**, dengan daya dari USB laptop dan telemetri melalui Wi-Fi. Paket CRC-valid terbaru dikirim tiap paling cepat **3 detik**; paket baru selama request berjalan menggantikan antrean untuk pengiriman berikutnya. Permintaan sesi dan retry mengikuti batas 3 detik yang sama. Tidak ada pengiriman jika belum ada paket valid atau jika LoRa sudah timeout. Alamat server diambil dari `SERVER_HOST` bila diisi, atau ditemukan otomatis lewat UDP.

Wi-Fi mulai 3 detik setelah persiapan receiver selesai, sebagai station di `WIFI_SSID` dengan `WIFI_PASSWORD`. Selama jeda ini LoRa dan buzzer tetap dilayani. Modem sleep dipakai agar CPU tetap tersedia, daya pancar dibatasi 17,5 dBm, dan percobaan sambung ulang diberi jarak 30 detik. Batas daya dapat mengurangi jangkauan; penghematan arus belum diukur. Pilihan ini ada di `receiver_options.h`: `SIAGA_SEND_INTERVAL_MS`, `SIAGA_WIFI_STARTUP_MS`, dan `SIAGA_WIFI_TX_POWER_DBM`; unggah ulang setelah mengubahnya.

Koneksi TCP, penulisan, dan pembacaan HTTP dikerjakan bertahap; batas satu percobaan 500 ms diperiksa dari loop. Serial LoRa diproses paling banyak 512 byte per pemanggilan. Buffer request dibatasi 768 byte; HMAC-SHA-256 memakai konteks kunci BearSSL yang digunakan kembali. Log rinci tetap aktif dan CRC memakai algoritme bitwise ringkas. Buzzer diatur LOW di awal `setup()`, dan alasan reset dicetak pada serial 115200 baud. LCD 0x27 dipindai lebih dahulu; receiver tetap berjalan bila LCD tidak terpasang. Tampilan pembuka 1,5 detik melayani LoRa, tetapi inisialisasi pustaka LCD yang terpasang masih memiliki jeda sekitar satu detik. Trafik UART penuh saat jeda itu dapat kehilangan byte dan kemudian disinkronkan kembali pada frame valid berikutnya.

Pin memakai nomor GPIO tetap untuk NodeMCU ESP8266: RX LoRa **14 / D5**, TX LoRa **12 / D6**, buzzer **16 / D0**, SDA LCD **4 / D2**, dan SCL LCD **5 / D1**. Data LCD/buzzer lokal mengikuti setiap paket valid; interval telemetri tidak menunda alarm lokal. Pada UART yang terus terisi, pengiriman HTTP dapat tertunda sampai tersedia batas frame yang kosong.

Kompilasi diverifikasi untuk target **NodeMCU ESP8266 / ESP-12E** dengan **ESP8266 core 3.1.2**, pengaturan cache/IRAM bawaan, serta **LiquidCrystal I2C 1.1.2**. Core menyediakan SoftwareSerial, Wire, Wi-Fi, UDP, lwIP, dan BearSSL; pasang pustaka LCD secara terpisah. Salin seluruh folder sketch, termasuk semua `.h`. Periksa Serial Monitor: firmware mencetak status Wi-Fi, IP ESP8266, dan alamat server yang ditemukan. Hasil kompilasi, benchmark desktop, serta batas verifikasi tanpa perangkat tersedia di [`firmware/verification/README.md`](firmware/verification/README.md).

> **Batas sistem:** jaringan lokal dan catu daya harus tetap berjalan. Wi-Fi hotspot/WPA2, kunci API, HMAC, perlindungan pengiriman ulang, batas input dan firewall membatasi akses sesuai rancangan. Sambungan HTTP lokal tidak terenkripsi dari ujung ke ujung. Untuk informasi yang harus dirahasiakan dari klien Wi-Fi, gunakan gateway TLS yang dikelola dan uji secara khusus.


## Konfigurasi privat

`.env` berisi `WIFI_SSID`, `WIFI_PASSWORD`, `SERVER_HOST`, `API_KEY`, dan `SIGNING_KEY`. Setelah konfigurasi disimpan, jalankan `mulai.bat` untuk menyinkronkan `firmware\siaga_lora_rx\secrets.h` secara otomatis. **Unggah ulang receiver setelah SSID, sandi Wi-Fi, atau kunci berubah.** Data hanya dibagikan kepada klien pada jaringan lokal; API penerimaan sensor memvalidasi isi, memverifikasi HMAC-SHA-256, menerima urutan counter baru sekali, dan membatasi frekuensi per IP.

### Menggunakan Wi-Fi/hotspot sendiri

`WIFI_SSID` harus 1–32 karakter. `WIFI_PASSWORD` harus **8–63 karakter ASCII yang dapat dicetak**, termasuk huruf, angka, spasi, dan simbol. Buka `.env` (bukan `.env.example`) di folder instalasi, lalu ubah baris berikut. Contoh format, bukan nilai yang harus digunakan:

```dotenv
WIFI_SSID="Hotspot HP Saya"
WIFI_PASSWORD="Sandi pilihan Anda!42"
SERVER_HOST=
```

Gunakan tanda kutip agar karakter `#` dan spasi terbaca sebagai bagian nilai. Tanda kutip pembungkus bukan bagian sandi. Jika sandi berisi kutip ganda, gunakan kutip tunggal sebagai pembungkus, misalnya `WIFI_PASSWORD='Pintu"air#42'`. Tab, baris baru, dan karakter non-ASCII seperti emoji tidak didukung.

`SERVER_HOST` kosong berarti deteksi otomatis. Jika jaringan memblokir broadcast UDP, isi dengan alamat IPv4 laptop dari konsol startup, misalnya `SERVER_HOST=192.168.1.10`.

Hentikan server dengan `Ctrl+C`, simpan `.env`, jalankan `mulai.bat`, lalu unggah ulang sketch receiver dari folder instalasi yang sama. Sambungkan kembali laptop dan ponsel ke Wi-Fi/hotspot tersebut. Tidak perlu menghapus `.env` atau `secrets.h`, dan tidak perlu mengubah `API_KEY` maupun `SIGNING_KEY`; biarkan kedua kunci tersebut berupa nilai acak yang sudah dibuat.

## Pemecahan masalah

- Dashboard tetap **Menunggu data**: pastikan laptop dan ESP8266 tersambung ke SSID yang sama, `secrets.h` sudah dibuat ulang dari `.env` dan firmware sudah diunggah ulang, lalu periksa Serial Monitor untuk `WiFi terhubung`, IP ESP8266, dan `Server ditemukan`. Jika server tidak ditemukan, matikan isolasi klien/AP isolation pada hotspot atau isi `SERVER_HOST` dengan alamat IPv4 laptop lalu unggah ulang.
- HP tidak dapat membuka dashboard: pastikan server menampilkan alamat Wi-Fi, `mulai.bat` berjalan pada port 3000, dan firewall laptop membolehkan TCP+UDP port 3000 untuk subnet lokal. Jalankan `windows\atur-jaringan.ps1` pada adapter Wi-Fi yang benar.
- “Kunci sensor tidak valid” atau `401`: `.env` dan `secrets.h`/receiver tidak lagi cocok. Jalankan skrip setup; unggah ulang receiver.
- Pesan `WIFI_SSID` atau `WIFI_PASSWORD`: isi nama dan sandi Wi-Fi/hotspot yang sama dengan laptop. Sandi 8–63 karakter ASCII; bungkus spasi atau `#` dengan tanda kutip. Jika instalasi lama tidak menanyakan SSID, perbarui `scripts\setup.js` dari versi terbaru.
- Kompilasi firmware gagal: gunakan dukungan ESP8266 3.1.2 dan pustaka `LiquidCrystal_I2C` yang menyediakan `init()`; buka sketch **dari** folder bernama sama seperti `.ino`, dengan seluruh header di dalamnya. Jalankan `mulai.bat` untuk menghasilkan `secrets.h` yang memuat `SIAGA_WIFI_SSID`.
- Upload gagal pada tahap koneksi: tutup Serial Monitor dan periksa kabel USB data serta port COM. Pada NodeMCU, lepas periferal, tahan FLASH, tekan-lepas RST, mulai upload pada 115200 baud, lalu lepas FLASH saat penulisan dimulai. Simpan pesan error uploader bila tetap gagal. Perubahan firmware belum memverifikasi masalah daya, wiring, boot, atau upload pada perangkat fisik.
- Status LoRa terhenti: periksa catu daya transmitter/receiver, baud UART 9600, antena, format field dan CRC, lalu lihat serial monitor.
- Untuk keluar, tekan `Ctrl+C` pada jendela server. Log yang telah ditulis akan tetap tersimpan.

## Pemeriksaan

`npm test` menguji autentikasi, validasi, tanda tangan, penolakan replay, pemulihan log, pembatasan origin, pembatasan akses berkas, dan deteksi server UDP. Jalankan perintah ini di folder kerja yang dependensinya terpasang.

Pengujian firmware tanpa perangkat menggunakan `scripts/verify-firmware.mjs` dan `scripts/simulate-receiver.mjs` dengan toolchain C++ desktop dan source core ESP8266; perintah dan hasil lengkap ada di [`firmware/verification/README.md`](firmware/verification/README.md). Simulator menjalankan sketch yang sama dengan model waktu, serial dan jaringan; tidak mengemulasi listrik, radio, interupsi SDK atau watchdog. GitHub Actions menjalankan tes Node dan mengompilasi target NodeMCU ESP8266 dengan rahasia sintetis dalam salinan sementara. Ke-11 tes aplikasi yang sudah ada dipertahankan tanpa perubahan; pengujian firmware berada di folder terpisah dan dijalankan secara eksplisit.
