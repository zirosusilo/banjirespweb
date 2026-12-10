# SIAGA-LoRa

Dashboard peringatan banjir lokal berbahasa Indonesia untuk ESP8266. Server, tampilan, demo, grafik, suara, dan log berjalan tanpa layanan cloud atau internet. Internet hanya diperlukan **di komputer pembuat paket offline**, untuk mengambil Node.js resmi beserta checksum SHA-256 dan mengunduh Express saat mempersiapkan aplikasi.

**Untuk instruksi instalasi langkah demi langkah, lihat [`INSTALASI.md`](INSTALASI.md).** Panduan tersebut mencakup pembuatan ZIP offline, instalasi laptop tanpa internet, koneksi Wi-Fi dan IP statis, pengunggahan firmware, demo, log, serta pemecahan masalah.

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

Saat pertama dijalankan, `mulai.bat` membuat rahasia berbeda secara acak untuk kunci API, tanda tangan sensor, dan Wi-Fi. `.env` serta `firmware\siaga_lora_rx\secrets.h` tersimpan hanya di komputer tujuan dan tidak dimasukkan ke ZIP. Alamat laptop, URL dashboard dan sandi Wi-Fi ditampilkan di konsol operator saat startup. Jaga konsol startup agar tidak terlihat oleh tamu. Simpan sandi; kunci pada firmware dibuat dari konfigurasi `.env` yang sama.

Untuk menguji langsung dari folder sumber yang membutuhkan konfigurasi: jalankan `npm install`, `npm run setup`, lalu `npm start`. Untuk komputer yang sengaja tidak mendapatkan Node.js atau internet, gunakan ZIP mandiri di atas. Simpan ZIP, salinan cadangan dan sandinya secara pribadi.

## Wi-Fi privat dan delapan perangkat

1. Sambungkan laptop ke Wi-Fi **SIAGA-LoRa-AP** memakai sandi dari `WIFI_PASSWORD` pada `.env` lokal; jawab “tetap sambungkan” bila Windows menyebut jaringan tanpa internet.
2. Di PowerShell **Administrator**, jalankan skrip pada adapter Wi-Fi yang tersambung. Skrip menolak mengubah adaptor dengan IP statis lain dan membatasi firewall ke jaringan lokal:

   ```powershell
   Set-ExecutionPolicy -Scope Process Bypass
   .\windows\atur-jaringan.ps1 -InterfaceAlias "Wi-Fi"
   ```

   Lihat `Get-NetAdapter` untuk nama adapter lain. Dashboard HP: `http://192.168.4.2:3000`. Setelah acara, pulihkan adapter DHCP dengan `-PulihkanDHCP`, atau pulihkan pengaturan manual sebelumnya melalui Pengaturan Windows.

ESP8266 menyediakan paling banyak **delapan sambungan Wi-Fi sekaligus**: satu laptop dan maksimal tujuh HP. Batas ini termasuk pembaca lain dan perangkat yang belum terputus. Password WPA2 dan batas perangkat membantu melindungi jaringan. Jangan tampilkan atau membagikan password maupun berkas rahasia kepada pengunjung.

Pastikan laptop aktif, sudah tersambung, dan `mulai.bat` masih berjalan. Status hidup dashboard merujuk pada pembaruan melalui server laptop, sedangkan status LoRa merujuk pada paket terbaru receiver. Data lama tetap kelihatan dengan tanda **DATA TERAKHIR**, waktu, pemberitahuan dan toast saat paket berhenti, lalu toast pemulihan saat paket kembali.

## Demo yang tidak mencampur data nyata

Klik dua kali `demo.bat`, atau jalankan `npm run demo`; demo memakai port `3001`, server dan folder `demo\storage\` terpisah. Banner **DATA SIMULASI** selalu tampil. Panel hanya dapat dikendalikan dari laptop lokal; dashboard pada HP dapat melihat data demonstrasi, tetapi tidak mengubahnya. Tombol demo menyediakan siklus otomatis, AMAN, SIAGA, BAHAYA, gangguan dan putusnya data. Tidak perlu menyalakan receiver.

## Pembacaan, suara dan kalibrasi

- Status aktual berasal dari perangkat: `AMAN` (hijau), `WASPADA` ditampilkan sebagai **SIAGA** (kuning), `BAHAYA` (merah) dan `GANGGUAN`.
- Alarm pola siaga dan bahaya menggunakan suara sintetis lokal tanpa rekaman atau layanan luar. Tekan **Aktifkan suara** sekali pada setiap browser agar browser mengizinkan audio. **Uji suara** memeriksa speaker; **Bisukan suara** menghentikan alarm pada browser tersebut. Alarm peramban bukan pengganti buzzer fisik maupun sistem peringatan resmi. Pertahankan tab dashboard terbuka.
- Sebelum titik acuan disetel, dashboard menunjukkan **Jarak sensor**. Buka **Kalibrasi pengukuran** dan isi tinggi sensor dari dasar atau titik nol dalam cm untuk menampilkan tinggi air dari rumus `tinggi acuan − DIST`. Kalibrasi browser tersimpan pada perangkat operator itu. Operator dapat mengatur kalibrasi tetap bersama melalui `SENSOR_HEIGHT_CM` pada `.env`, kemudian memulai ulang server. Sesuaikan dengan posisi pemasangan nyata sebelum mengandalkannya.
- Status alarm ditetapkan pengirim LoRa; **kalibrasi tampilan tidak mengubah ambang status perangkat**. Ambang tidak ditebak. Pembacaan di luar acuan diberi tanda `—`; periksa posisi sensor dan kalibrasi. Nilai sensor mentah tetap ada pada berkas JSONL. Koordinat tampil tanpa internet; tautan peta memerlukan koneksi internet.
- Bila pesan LoRa tidak masuk lagi, server menggunakan batas dua detik untuk memberi tahu dashboard. Atur `STALE_MS` di `.env` agar sesuai interval pengiriman transmitter; nilai minimum yang diizinkan server adalah satu detik. Perubahan diterapkan setelah server dimulai ulang.

## Log dan data lokal

Log append-only berada di `server\storage\YYYY-MM-DD-NNN.jsonl`: waktu laptop menerima paket, status, koordinat, jarak mentah, pompa dan nomor paket. Berkas hari baru dibuat otomatis; tiap bagian dibatasi sekitar 8 MB. Penyimpanan default **30 hari** dan dipangkas otomatis. Atur `LOG_RETENTION_DAYS` (1–365) pada `.env` untuk mengubahnya. Daftar Arsip mengunduh JSONL mentah atau CSV yang dapat dibuka di Excel. Tombol ekspor lain mengunduh 50 paket terakhir.

Sebaiknya atur waktu Windows sebelum acara. Waktu log ISO berasal dari jam sistem server dan ditulis dalam UTC; tanggal pada nama log juga memakai UTC. Jika ruang disk habis, dashboard memperingatkan kegagalan simpan dan menolak kiriman berikutnya agar data tidak dianggap sudah tersimpan. Jangan hapus atau sunting log aktif saat server berjalan.

## Menyiapkan ESP8266 saat perangkat tersedia

Receiver berada di `firmware\siaga_lora_rx\siaga_lora_rx.ino`. Jalankan `mulai.bat` sekali untuk membuat `firmware\siaga_lora_rx\secrets.h` dari `.env` **sebelum** mengunggah sketch. Jangan salin sketch ke folder publik dan jangan masukkan `secrets.h` ke paket, tangkapan layar atau repositori. Hapus `.env` dan `secrets.h` sebelum membagikan folder sumber. Pembuat paket offline secara sengaja mengeluarkan keduanya.

Sketch mempertahankan fungsi layar, CRC, buzzer dan penerimaan LoRa. Satu paket CRC-valid terbaru dikirim tiap paling cepat satu detik; tidak ada penantian respons HTTP dalam pembacaan serial. Klien menulis data sedikit-sedikit, membatasi umur permintaan menjadi 500 ms dan melayani lagi serial LoRa di setiap putaran. Sambungkan perangkat pembaca NodeMCU pada jaringan Wi-Fi tersebut dan atur alamat IPv4 laptop `192.168.4.2`. Pasang dukungan ESP8266 dan pustaka LCD I²C yang dipakai sketch di Arduino IDE. Periksa log Serial Monitor dan terima satu paket uji sebelum pemasangan lapangan.

> **Batas sistem:** jaringan lokal dan catu daya harus tetap berjalan. Wi-Fi WPA2, kunci API, HMAC, perlindungan pengiriman ulang, batas input dan firewall membatasi akses sesuai rancangan. Sambungan HTTP lokal tidak terenkripsi dari ujung ke ujung. Untuk informasi yang harus dirahasiakan dari klien Wi-Fi, gunakan gateway TLS yang dikelola dan uji secara khusus.


## Konfigurasi privat

`.env` berisi `API_KEY`, `SIGNING_KEY`, dan `WIFI_PASSWORD`. Saat merotasi salah satu kunci, simpan `.env`, hapus `firmware\siaga_lora_rx\secrets.h` lalu mulai ulang aplikasi agar berkas header firmware digenerate ulang. **Unggah ulang receiver setelah kunci berubah.** Buat ZIP baru setelah sinkronisasi bila mengganti kunci pada paket yang belum dipakai. Data hanya dibagikan kepada klien pada jaringan lokal; API penerimaan sensor memvalidasi isi, memverifikasi HMAC-SHA-256, menerima urutan counter baru sekali, dan membatasi frekuensi per IP.

## Pemecahan masalah

- Jika orang lain sudah terhubung, maks. satu laptop + tujuh HP; putuskan perangkat yang tidak diperlukan.
- Koneksi internet dialihkan: putuskan sambungan jaringan internet lama dan pilih **tetap sambungkan**. GPS, dashboard, log, grafik dan bunyi alarm tetap berjalan lokal.
- HP tidak dapat membuka dashboard: pastikan laptop `192.168.4.2`, `mulai.bat` berjalan pada port 3000, dan firewall laptop membolehkan jaringan lokal. Jalankan skrip jaringan sekali pada adapter Wi-Fi yang benar.
- “Kunci sensor tidak valid” atau `401`: `.env` dan `secrets.h`/receiver tidak lagi cocok. Jalankan skrip setup; unggah ulang receiver.
- Upload firmware gagal: pastikan dukungan ESP8266 yang dipasang memuat SoftwareSerial ESP8266 terkini serta library `LiquidCrystal_I2C`; upload sketch **dari** folder bernama sama seperti `.ino`.
- Status LoRa terhenti: periksa catu daya transmitter/receiver, baud UART 9600, antena, format field dan CRC, lalu lihat serial monitor.
- Untuk keluar, tekan `Ctrl+C` pada jendela server. Log yang telah ditulis akan tetap tersimpan.

## Pemeriksaan

`npm test` menguji autentikasi, validasi, tanda tangan, penolakan replay, pemulihan log, pembatasan origin dan pembatasan akses berkas. Jalankan perintah ini di folder kerja yang dependensinya terpasang.
