# Verifikasi firmware tanpa perangkat

Firmware receiver berhasil dikompilasi sebelum dan sesudah perubahan dengan konfigurasi yang sama: `esp8266:esp8266:nodemcuv2`, ESP8266 core **3.1.2**, Xtensa GCC **10.3.0**, CPU 80 MHz, cache 32 KiB / IRAM 32 KiB, dan LiquidCrystal I2C **1.1.2**. Kedua build memakai SSID dan kunci sintetis yang sama pada salinan terisolasi. Konfigurasi privat instalasi tidak digunakan untuk pengukuran.

Tidak ada perangkat ESP8266 yang tersambung selama verifikasi. Hasil kompilasi, hasil model desktop, dan waktu eksekusi di ESP8266 merupakan hal berbeda. Boot, upload, gangguan listrik, penggunaan heap saat Wi-Fi aktif, serta waktu loop pada ESP8266 belum diukur.

## Hasil memori dari ELF

| Ukuran | Sebelum | Sesudah | Perubahan |
|---|---:|---:|---:|
| Kode dalam IRAM | 29.791 byte | 29.791 byte | tetap |
| Cadangan cache instruksi | 32.768 byte | 32.768 byte | tetap |
| IRAM + cache dalam laporan Arduino | 62.559 / 65.536 byte | 62.559 / 65.536 byte | tetap, 95% |
| Data/konstanta/global statis dalam RAM | 30.876 byte | 30.820 byte | turun 56 byte |
| Kode/konstanta dalam flash | 269.708 byte | 265.412 byte | turun 4.296 byte, sekitar 1,59% |

Laporan 95% mencakup cache yang dicadangkan; ruang kode IRAM yang tersisa pada pengaturan ini sekitar **2.977 byte**. Seluruh simbol kode IRAM berukuran sama sebelum dan sesudah perubahan. Optimasi ini tidak mengurangi IRAM dan tidak membuktikan bahwa IRAM menjadi penyebab perangkat berhenti sebelumnya.

RAM statis bukan ukuran puncak heap. Buffer HTTP 768 byte sekarang berada dalam penyimpanan statis; versi awal memesan String HTTP 1.024 byte di heap dan membuat String sementara untuk JSON, teks tanda tangan dan format HTTP. Serialisasi request serta HMAC kini tidak membuat alokasi dinamis sendiri. lwIP, Wi-Fi, penerimaan String LoRa dan pustaka lain masih memakai memori dinamis. Penurunan heap nyata tidak dikuantifikasi tanpa perangkat.

Laporan build mentah: [`build-original.txt`](build-original.txt) dan [`build-optimized.txt`](build-optimized.txt). Pustaka LCD menyatakan arsitektur AVR pada metadata dan menghasilkan peringatan yang sama pada kedua build; kompilasi berhasil. Fungsi LCD tetap memerlukan pemeriksaan pada perangkat.

## Benchmark CPU desktop

Windows x64, MinGW GCC **16.2.0**, `-O2`. Harness mengambil implementasi CRC awal langsung dari snapshot sketch, lalu membandingkannya dengan fungsi baru. Fungsi CRC baru menggunakan tabel 512 byte di flash pada ESP8266. Model String desktop memakai `std::string`, sehingga biaya akses String dan akses tabel flash tidak meniru prosesor ESP8266.

Benchmark terakhir menjalankan **250.000 CRC per trial**, sembilan trial per versi, dengan urutan versi bergantian dan 64 payload bervariasi berukuran 75 byte.

| Waktu untuk 250.000 CRC | Sebelum | Sesudah |
|---|---:|---:|
| Median 9 trial | 332,8919 ms | 69,7634 ms |
| Trial tercepat dalam pengukuran terakhir | 317,0045 ms | 67,7470 ms |

Perbandingan median: **4,77× lebih cepat untuk operasi CRC pada desktop ini**. Waktu tercepat sesudah perubahan sekitar **0,271 µs per CRC** pada PC. Ini bukan waktu CRC di ESP8266 atau percepatan sistem keseluruhan. Angka 20× belum terbukti.

## Perubahan yang diperiksa

- TCP memakai callback lwIP untuk memulai koneksi, mengantrekan paling banyak 256 byte per loop, dan membaca paling banyak 128 byte respons per loop. Tidak ada penantian sinkron `WiFiClient::connect()` atau flush sebelum pembatalan. Deadline satu percobaan 500 ms diperiksa dari loop.
- Request dibatasi 768 byte, JSON dibatasi 256 byte, respons dibatasi 4.096 byte, dan data TCP yang belum dikonsumsi dibatasi 1.536 byte. Buffer kecil ditolak tanpa mengirim request terpotong.
- Konteks kunci HMAC-SHA-256 digunakan kembali. Input tanda tangan tetap `nonce + "\n" + boot + "\n" + counter + "\n" + body`. Header API key, nonce, boot dan counter tetap diperlukan; backend menolak replay.
- Sampel terbaru disalin saat paket valid masuk. Paket baru yang tiba selama request sedang berjalan tetap diantrekan untuk percobaan berikutnya. Jarak percobaan minimal 1.000 ms dipertahankan.
- Frame LoRa yang tergabung atau melampaui buffer dapat disinkronkan kembali pada awalan `GPS=`. Overflow membuang frame rusak; CRC tetap diperiksa sebelum data dipakai. NaN, infinity dan sequence di luar rentang ditolak.
- Buzzer LOW menjadi tindakan pertama di `setup()`. Tampilan pembuka 1,5 detik tetap melayani LoRa dan buzzer. Fungsi LCD dan pola alarm dipertahankan untuk paket valid.
- Semua komentar asli pada sketch dan `telemetry.h` dipertahankan persis dan dalam urutan semula.

## Cakupan pengujian

**11 tes aplikasi yang sudah ada lulus, 0 gagal, 0 dilewati.** SHA-256 `tests/server.test.js`, `tests/setup.test.js`, dan `package.json` sama dengan snapshot awal. Durasi test runner awal 7.512,2245 ms; pengujian sesudah perubahan 25.257,0349 ms dilakukan bersamaan dengan kompilasi dan benchmark. Waktu suite ini tidak dipakai sebagai ukuran performa firmware.

**14 kelompok pemeriksaan C++ tambahan lulus**: CRC terhadap 10.000 payload acak dan vektor Modbus; startup; pengambilan field; validasi paket; pemulihan frame serial; batas koordinat; request maksimum/buffer kecil; respons HTTP terfragmentasi dan invalid; TCP timeout/backpressure; kepemilikan rantai pbuf, node kosong, FIN/reset/overflow; session/POST/throttle/counter; LoRa saat jaringan gagal; batas kerja UDP; serta LCD dan pola buzzer.

Model waktu, GPIO, serial dan TCP dikendalikan harness. Tes kepemilikan buffer memakai model pbuf dan callback; ini menguji logika aplikasi, bukan implementasi lwIP nyata atau interupsi SoftwareSerial. Kompilasi ESP8266 memakai header dan pustaka core yang sebenarnya.

Pemeriksaan integrasi menjalankan kode C++ pembuat request dengan BearSSL dari core yang sama, memverifikasi tanda tangannya secara independen dengan Node, lalu mengirim body dan header ke backend nyata pada loopback: **204 diterima**, pengiriman ulang **409 ditolak**. Seluruh pemeriksaan memakai kunci sintetis dan penyimpanan sementara.

Hasil terstruktur, hash source, hash tes asli, serta lingkungan pengukuran tersimpan di [`results.json`](results.json).

## Menjalankan ulang

Pasang dependensi aplikasi dan siapkan compiler C++ desktop yang menyediakan `g++`, serta source ESP8266 core **3.1.2**. Simpan snapshot sketch sebelum perubahan di luar folder receiver aktif; snapshot perlu memuat `.ino` dan `telemetry.h`. Kredensial aslinya tidak diperlukan.

```powershell
npm test
node scripts/verify-firmware.mjs "C:\path\esp8266\3.1.2" "C:\path\snapshot\siaga_lora_rx" "C:\mingw64\bin\g++.exe"
```

Argumen terakhir opsional dapat menentukan folder artefak. Jika tidak diberikan, skrip membuat folder sementara dan menampilkan lokasinya. Skrip menyalin source aktif tanpa `secrets.h`, membuat konfigurasi sintetis, memeriksa komentar asli, membangun pemeriksaan desktop, menjalankan benchmark, lalu memeriksa integrasi backend.

Untuk membandingkan memori, kompilasikan snapshot dan source aktif dengan board, core, pustaka, opsi CPU/cache serta konfigurasi sintetis yang sama. Perbandingan di atas memakai `arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2 --build-path <folder-build> <folder-sketch>`. Build komputer ini menggunakan path pendek melalui drive sementara agar toolchain tidak terkena batas panjang path Windows. Waktu kompilasi bukan waktu eksekusi firmware.

## Batas performa yang masih ada

Pada UART **9.600 baud, 8N1**, tiap byte memerlukan 10 bit. Frame 100 byte membutuhkan sekitar **104,17 ms** untuk melewati UART, di luar waktu radio. Pengiriman telemetry sengaja dibatasi paling cepat satu percobaan setiap **1.000 ms**. Waktu Wi-Fi, radio, LCD, SDK dan server juga tetap berpengaruh.

Versi awal memiliki timeout koneksi sinkron 300 ms; source core 3.1.2 juga menunjukkan flush maksimal 300 ms pada jalur `WiFiClient::abort()` ketika masih ada data yang belum diakui. Itu batas yang dikonfigurasi, bukan durasi yang diamati di perangkat. Jalur tersebut telah diganti dengan operasi bertahap dan pembatalan langsung. Deadline baru 500 ms membatasi usia percobaan HTTP, bukan berarti loop berhenti selama 500 ms.

Belum ada bukti bahwa seluruh sistem mencapai performa terbaik yang mungkin. Batas UART dan throttle tetap berlaku, sedangkan pengukuran siklus loop, heap dan kehilangan byte pada perangkat diperlukan untuk menilai perbaikan runtime sesungguhnya.
