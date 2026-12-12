# Verifikasi receiver satu ESP8266

Versi ini memakai USB laptop sebagai catu daya dan Wi-Fi untuk telemetri. Interval pengiriman serta permintaan sesi/retry default **3.000 ms**, jeda startup Wi-Fi **3.000 ms setelah persiapan receiver**, retry Wi-Fi **30.000 ms**, dan deadline HTTP **500 ms**. Log rinci dipertahankan. Tabel CRC 512 byte dihapus sesuai persetujuan pengguna; CRC memakai implementasi bitwise ringkas.

Tidak dilakukan upload atau pengujian perangkat fisik. Model desktop menjalankan source sketch sebenarnya dengan platform tiruan; kompilasi target memakai core dan pustaka sebenarnya. Interupsi SoftwareSerial/SDK, radio, USB, regulator, watchdog, heap dan waktu CPU ESP8266 tidak diemulasi. Hasil ini belum membuktikan kestabilan listrik atau menjelaskan penyebab board sebelumnya berhenti.

## Kompilasi dan memori

Target **NodeMCU ESP8266 `esp8266:esp8266:nodemcuv2` berhasil dikompilasi** dengan ESP8266 core **3.1.2**, Xtensa GCC **10.3.0**, CPU 80 MHz, cache 32 KiB / IRAM 32 KiB, dan LiquidCrystal I2C **1.1.2**. Build terisolasi memakai kredensial sintetis. Tidak ada target board lain yang dikompilasi untuk laporan ini. Laporan build: [`build-nodemcuv2.txt`](build-nodemcuv2.txt).

| Ukuran ELF NodeMCU | Baseline awal | Sebelum safety refactor | Snapshot tabel CRC | Versi saat ini |
|---|---:|---:|---:|---:|
| RAM statis | 30.876 byte | 30.868 byte | 30.820 byte | 31.096 byte |
| Kode IRAM | 29.791 byte | 29.791 byte | 29.791 byte | 29.791 byte |
| Cadangan cache instruksi | 32.768 byte | 32.768 byte | 32.768 byte | 32.768 byte |
| IRAM + cache pada laporan Arduino | 62.559 / 65.536 byte | 62.559 / 65.536 byte | 62.559 / 65.536 byte | 62.559 / 65.536 byte |
| Kode/konstanta flash | 269.708 byte | 265.832 byte | 265.412 byte | 264.924 byte |

Dibanding versi tepat sebelum safety refactor, fixed buffers, span parser, batas jarak bersama dan parser HTTP terminal menambah **228 byte RAM statis** dan mengurangi **908 byte flash**. Snapshot tabel CRC yang lebih lama tercatat terpisah; dibanding snapshot tersebut, perubahan adalah **+276 byte RAM** dan **−488 byte flash**. Dibanding baseline awal, flash turun **4.784 byte**, sekitar **1,77%**, sementara RAM statis bertambah **220 byte**. Angka IRAM 95% mencakup cache yang dicadangkan; sisa ruang kode IRAM sekitar **2.977 byte** dan tidak berubah.

RAM statis bukan puncak heap saat berjalan. Request 768 byte dan JSON 256 byte menggunakan buffer tetap; state paket, field sensor, dan LCD tidak menggunakan `String` dinamis. Serializer dan konteks kunci HMAC juga tidak membuat alokasi dinamis sendiri. Wi-Fi, lwIP dan pustaka lain masih memakai heap. Peringatan metadata pustaka LCD yang menyebut AVR ada pada build; kompilasi berhasil, fungsi fisiknya belum diuji. [`build-original.txt`](build-original.txt) menyimpan laporan baseline; [`build-optimized.txt`](build-optimized.txt) sekarang merupakan salinan laporan NodeMCU saat ini.

## Pengujian yang lulus

**11 tes Node asli lulus, 0 gagal, 0 dilewati** (`npm test`, durasi run tercatat di `results.json`). SHA-256 kedua berkas tes, `package.json`, dan suite firmware lama sama dengan snapshot awal. Durasi runner bukan ukuran kecepatan firmware.

**14 kelompok pemeriksaan firmware lama lulus** tanpa mengubah `firmware_checks.cpp`. Runner membuat salinan sementara dan menyesuaikan hanya assignment fixture agar sesuai array tetap; seluruh assertion sumber asli tetap utuh. Pemeriksaan mencakup CRC dan 10.000 payload acak, startup, field, validasi paket, resinkronisasi frame, koordinat, batas request, parser HTTP, TCP timeout/backpressure, lifecycle pbuf/FIN/reset/overflow, sesi/POST/counter, LoRa saat jaringan gagal, batas UDP, serta LCD/buzzer. Runner menggunakan opsi yang tetap didukung `SIAGA_SEND_INTERVAL_MS=1000` dan `SIAGA_WIFI_STARTUP_MS=0` untuk assertion lama tersebut. Pengujian default produksi dilakukan terpisah.

Integrasi menjalankan pembuat request C++ dengan BearSSL dari core yang sama, membandingkan tanda tangan dengan Node HMAC, dan mengirim ke backend nyata pada loopback: **204 diterima**, replay **409 ditolak**. Penyimpanan sementara dan kunci sintetis digunakan.

**5 pemeriksaan safety tambahan dan 9 skenario model trafik default 3 detik lulus**. Safety suite memeriksa batas jarak, matriks status untuk jarak `-1`, atomic state pada penolakan kapasitas/sequence, batas sequence uint32, hasil antrean telemetri, batas 16 kolom LCD, parser HTTP terminal, nol pemanggilan `operator new` pada validasi packet span, dan urutan preload GPIO16. Format LCD jarak maksimum adalah `Jarak: 100000 cm` (16 kolom); nomor LoRa tampil dalam 8 digit heksadesimal, misalnya `LoRa #FFFFFFFF`. Status antrean membedakan data masuk antrean, sequence duplikat, dan sample invalid. Setiap skenario dijalankan sebagai proses baru agar waktu, state statis dan alokasi tidak terbawa dari skenario lain. Model memasukkan byte pada 9.600 baud/8N1 ke antrean 512 byte, memperhitungkan waktu serialisasi log 115.200 baud, dan memanggil callback TCP terfragmentasi. Model LCD memasukkan jeda 1.050 ms dari dua `delay()` utama pustaka; biaya mikrodetik/I2C dan interupsi tidak disimulasikan.

| Skenario | Hasil model |
|---|---|
| ESP/USB tanpa periferal, 60 detik | LCD tidak diinisialisasi; buzzer LOW; tidak ada request sensor tanpa data valid. |
| LCD startup dengan UART penuh | 496 byte meluap, 6 frame awal tidak diproses; frame berikutnya pulih. Tidak ada overflow tambahan sesudah startup. |
| UART penuh sampai 60 detik lalu 2 paket/detik | Penerimaan pulih setelah startup; HTTP dapat menunggu sela frame dan kembali mengirim saat trafik normal. |
| Trafik stabil satu jam, 2 paket/detik | **7.200 dari 7.200 frame valid diproses**, 0 byte hilang, antrean tertinggi 217 byte termasuk startup; 1 sesi + **1.198 POST**. Log tetap aktif, sekitar 1.196.390 byte. |
| Kegagalan jaringan 10 menit | **1.200 dari 1.200 frame diproses**, 0 byte hilang; koneksi timeout/reset, HTTP 409/503, respons terlalu panjang/tidak lengkap, kehilangan Wi-Fi dan rediscovery diperiksa. |
| Wi-Fi tidak tersedia 2 menit | **240 dari 240 frame diproses**, 0 byte hilang; 4 pemanggilan sambung dengan jarak minimal 30 detik. |
| CRC rusak dan flood | 160 frame valid diproses, 80 CRC rusak ditolak; injeksi 1.700 byte dengan antrean pengujian diperbesar membuktikan batas 512 byte per pemanggilan, lalu satu frame pemulihan diterima. UDP flood dibatasi 2 datagram per pass. |
| Rollover `millis()` 32 bit | 240 frame diproses melewati wrap; startup, timeout dan jarak request tetap benar. |
| Counter maksimum | Boot ID diperbarui sebelum counter dipakai kembali, request berikutnya memakai identitas baru. |

Semua skenario memeriksa jarak request minimal 3.000 ms, parameter station/modem sleep/daya, retry Wi-Fi minimal 30 detik, dan pelepasan PCB/pbuf pada akhir. Seluruh timestamp `millis()` menggunakan `uint32_t`, sehingga aritmetika wrap identik pada host Linux 64-bit, Windows, dan ESP8266 32-bit. Skenario bertrafik memeriksa bahwa timeout LoRa menurunkan buzzer setelah pengirim berhenti. Alokasi model TCP tertinggi satu PCB; ini bukan pengukuran heap ESP. Gap loop model tertinggi 16 ms pada trafik tersebut hanya mencakup waktu yang sengaja dimodelkan dan **bukan batas waktu loop perangkat**. Snapshot log model dibatasi 64 KiB; penghitung byte serta frame tetap mencakup seluruh run. Pemeriksaan zero-allocation menghitung C++ `operator new` pada pemanggilan parser span yang valid; source jalur utama juga menggunakan array stack dan tidak memanggil `String` helper.

Hasil terstruktur, ukuran tiap target, hasil historis, hash source dan hash tes tersimpan di [`results.json`](results.json). Hash source dibandingkan dengan salinan yang dikompilasi dan diuji. Semua komentar baris asli pada `.ino` dan `telemetry.h` tetap persis dan berurutan.

## Benchmark CRC saat ini

Windows x64, MinGW GCC **16.2.0**, `-O2`; 250.000 CRC per trial, sembilan trial dengan urutan bergantian dan 64 payload bervariasi berukuran 75 byte. Fungsi baseline diambil langsung dari snapshot awal.

| Waktu desktop | Baseline bitwise | CRC ringkas saat ini |
|---|---:|---:|
| Median 9 trial | 391,9177 ms | 380,4070 ms |
| Trial tercepat | 339,1650 ms | 347,4917 ms |

Rasio median **1,030×**: hasil praktis setara di desktop dalam noise trial. CRC ringkas mengutamakan penghapusan tabel sesuai pilihan pengguna. Hasil **4,77×** sebelumnya adalah benchmark tabel yang sudah dihapus, disimpan sebagai data historis di JSON. Tidak ada pengukuran CRC di ESP8266 atau bukti percepatan seluruh sistem 20×.

## Menjalankan ulang

Siapkan dependensi aplikasi, compiler C++ desktop, dan source ESP8266 core **3.1.2**. Suite lama memerlukan snapshot awal berisi `.ino` dan `telemetry.h`; simulator produksi dapat berjalan tanpa snapshot. Kedua skrip membuat salinan tanpa `secrets.h` privat dan menghasilkan kredensial sintetis. Workflow GitHub Actions (`.github/workflows/firmware.yml`) dikonfigurasi untuk menjalankan tes aplikasi, simulator/regresi, dan kompilasi NodeMCU dari salinan sementara dengan `secrets.h` sintetis; workflow memeriksa aturan `.gitignore` untuk path rahasia sebenarnya. Workflow belum dijalankan di runner hosted.

```powershell
npm test
node scripts/verify-firmware.mjs "C:\path\esp8266\3.1.2" "C:\path\snapshot\siaga_lora_rx" "C:\mingw64\bin\g++.exe"
node scripts/simulate-receiver.mjs "C:\path\esp8266\3.1.2" "C:\mingw64\bin\g++.exe"
```

Argumen terakhir opsional pada masing-masing skrip menentukan direktori artefak; tanpa argumen itu direktori sementara dibuat. Untuk mengukur memori, kompilasikan snapshot dan source aktif dengan core, board, opsi CPU/cache, pustaka dan kredensial sintetis yang sama. Contoh target: `arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2 --build-path <folder-build> <folder-sketch>`. Build ini memakai path pendek melalui drive sementara untuk menghindari batas panjang path Windows. Waktu build bukan waktu firmware.

## Batas praktis dan pemeriksaan perangkat berikutnya

Pada UART **9.600 baud, 8N1**, 100 byte memerlukan sekitar **104,17 ms** di luar waktu radio. Interval 3 detik sengaja membatasi traffic Wi-Fi dan kecepatan dashboard. LCD/buzzer tetap mengikuti setiap paket valid. Permintaan sesi juga memakai slot 3 detik, sehingga boot atau server restart dapat menambah satu slot sebelum POST pertama. Data lama ditandai server setelah **10 detik** secara default; `.env` instalasi lama perlu `STALE_MS=10000`. Timeout LoRa lokal tetap 2 detik.

Byte diproses paling banyak 512 per pemanggilan; TCP mengirim paling banyak 256 byte dan membaca paling banyak 128 byte per tahap loop. Deadline HTTP 500 ms membatasi usia percobaan, bukan penantian selama 500 ms. Jalur sinkron koneksi/flush sebelumnya telah diganti callback dan abort langsung. Biaya log, LCD, HMAC, SDK dan callback tetap memerlukan waktu nyata. Trafik UART tanpa sela dapat menunda request baru karena firmware mendahulukan frame yang sedang masuk.

Jeda startup dan pemeriksaan LCD membantu boot tanpa periferal. Modem sleep dan batas 17,5 dBm mempertahankan CPU untuk serial sambil mengatur aktivitas radio; penghematan arus belum diukur dan jangkauan dapat berkurang. `WiFi.begin()` serta SDK tetap memiliki perilaku yang tidak disimulasikan. Inisialisasi pustaka LCD yang terpasang masih bisa kehilangan frame pada trafik awal penuh seperti yang ditunjukkan model. Tidak ada fitur atau log lain yang dipangkas.

Belum ada bukti bahwa ini optimum absolut atau kebal reset. Pengukuran berikutnya memerlukan board: boot pertama tanpa periferal pada USB laptop, catat `Reset: ...` pada 115200 baud, lalu periksa penerimaan serial, heap dan loop selama Wi-Fi aktif dan saat hotspot/server dimatikan. Karakter ROM boot 74880 baud dapat terlihat acak pada monitor 115200. Kegagalan upload sebelumnya memerlukan teks error uploader untuk diagnosis; source dan simulasi tidak menentukan keadaan flash/regulator/USB fisik.
