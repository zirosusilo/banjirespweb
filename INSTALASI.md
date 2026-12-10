# Panduan instalasi SIAGA-LoRa

Panduan ini memisahkan **pembuatan paket** (perlu internet satu kali) dari **pemasangan dan pemakaian** (dapat sepenuhnya offline). Ikuti urutannya. Untuk akses dashboard di jaringan ESP8266 dibutuhkan satu laptop dan paling banyak tujuh ponsel.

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
3. Untuk menyiapkan kunci serta firmware **sebelum ESP8266 tersedia**, buka `C:\SIAGA-LoRa\mulai.bat`. Pada pemakaian pertama, aplikasi membuat `.env` dan `firmware\siaga_lora_rx\secrets.h`, lalu menampilkan sandi Wi-Fi di konsol operator.
4. Catat nama Wi-Fi `SIAGA-LoRa-AP` dan sandinya secara privat. Jangan arahkan konsol startup ke pengunjung atau proyektor. Setelah berkas dibuat, tekan `Ctrl+C` untuk menutup server sementara bila Anda sedang menyiapkan firmware terlebih dahulu.
5. Jangan pindahkan atau membuat salinan konfigurasi di antara folder setelah langkah ini. `.env` dan `secrets.h` berpasangan; gunakan keduanya dari folder pemasangan yang sama.

> File `.env` dan `secrets.h` sengaja tidak disertakan dalam ZIP. Setiap instalasi membuat kunci dan sandi sendiri. Menghapus salah satu file saat mengoperasikan alat dapat menyebabkan receiver dan server memakai kunci yang berbeda.

## C. Menyiapkan dan mengunggah firmware receiver

Lewati bagian ini selama perangkat belum tersedia. Firmware harus diunggah menggunakan rahasia dari **folder pemasangan yang sama** dengan aplikasi.

1. Pasang atau siapkan Arduino IDE, dukungan board ESP8266, kabel USB data, dan driver USB-serial board. Komponen pengembangan Arduino tidak disertakan dalam paket dashboard offline.
2. Pastikan Anda memakai receiver NodeMCU ESP8266 yang sesuai dengan proyek dan pustaka `LiquidCrystal_I2C` yang menyediakan metode yang sudah dipakai sketch, termasuk `init()`.
3. Buka sketch berikut dari folder pemasangan:

   ```text
   C:\SIAGA-LoRa\firmware\siaga_lora_rx\siaga_lora_rx.ino
   ```

   Sketch bergantung pada `SoftwareSerial` ESP8266, `Wire`, `ESP8266WiFi`, `WiFiClient`, `Crypto.h`, dan pustaka LCD tersebut. Jangan menyalin hanya `.ino`; berkas `telemetry.h` dan `secrets.h` di folder yang sama juga diperlukan.

4. Pilih board ESP8266 yang sesuai dengan model NodeMCU Anda di Arduino IDE, pilih port COM yang muncul saat board tersambung, lalu tekan **Verify**.
5. Jika kompilasi berhasil, tekan **Upload**. Jangan mengunggah firmware contoh atau sketch dari folder instalasi yang berbeda karena kunci API dan sandinya akan berbeda.
6. Buka Serial Monitor pada `115200` baud. Saat receiver menyala, periksa apakah Serial Monitor menampilkan bahwa Wi-Fi AP siap. Layar LCD, buzzer, dan penerimaan paket tetap berjalan tanpa laptop tersambung.
7. Pastikan transmitter yang ada mengirimkan format paket dan CRC yang dapat diterima receiver. Setelah laptop tersambung dan server aktif, tunggu paket CRC-valid untuk memverifikasi data masuk.

Firmware mempertahankan logika receiver yang tersedia dan mengirim telemetri terbaru paling cepat sekali per detik. Periksa instalasi pin, antena, catu daya, baud LoRa `9600`, format data, pustaka LCD, dan kecocokan firmware bila paket tidak muncul. Uji di meja sebelum penempatan di lapangan.

## D. Menjalankan jaringan dan dashboard

Ulangi bagian ini setiap kali menjalankan sistem.

1. Nyalakan receiver ESP8266 dengan firmware SIAGA-LoRa yang telah diunggah. ESP8266 menyiarkan jaringan WPA2 `SIAGA-LoRa-AP`.
2. Pada laptop operasi, buka **Settings → Network & internet → Wi-Fi**. Pilih `SIAGA-LoRa-AP`, masukkan sandi privat dari `.env` atau konsol startup, dan pilih agar tetap tersambung meskipun Windows memberi tahu jaringan tidak memiliki internet.
3. Buka `mulai.bat` dari folder `C:\SIAGA-LoRa`. Jendela server harus tetap terbuka. Browser akan mencoba membuka `http://localhost:3000` secara otomatis. Jika tidak, masukkan alamat tersebut secara manual.
4. Siapkan IP laptop agar ESP8266 dapat mengirim data ke alamat statis `192.168.4.2`:
   - Buka **PowerShell as Administrator** di jendela terpisah. Server boleh tetap berjalan.
   - Jalankan `Get-NetAdapter` dan catat nama adapter Wi-Fi yang tersambung ke `SIAGA-LoRa-AP`. Nama default biasanya `Wi-Fi`.
   - Jalankan perintah berikut. Ganti `Wi-Fi` jika nama adapter di laptop berbeda:

     ```powershell
     Set-ExecutionPolicy -Scope Process Bypass
     & "C:\SIAGA-LoRa\windows\atur-jaringan.ps1" -InterfaceAlias "Wi-Fi"
     ```

   Skrip hanya bekerja ketika tersambung ke SSID proyek. Skrip membatasi aturan firewall ke antarmuka dan subnet lokal, serta menolak adapter yang memiliki alamat IP manual lain. Jika muncul pesan tersebut, hentikan dan minta administrator jaringan meninjau pengaturan; jangan hapus konfigurasi manual yang tidak Anda kenali.

5. Pada ponsel pengunjung/operator, sambungkan Wi-Fi ke `SIAGA-LoRa-AP`, lalu buka:

   ```text
   http://192.168.4.2:3000
   ```

   ESP8266 dapat melayani hingga delapan perangkat Wi-Fi sekaligus. Satu slot dipakai laptop, sehingga batas yang direncanakan adalah tujuh ponsel.

6. Pada setiap browser yang membutuhkan alarm, tekan **Aktifkan suara** satu kali. Gunakan **Uji suara** untuk memeriksa speaker, dan **Bisukan suara** untuk mematikan alarm pada browser itu. Alarm tab browser tidak menggantikan buzzer receiver atau petugas.
7. Jika posisi sensor sudah diketahui, buka **Kalibrasi pengukuran** dan masukkan tinggi sensor dari dasar/titik nol dalam cm. Tanpa kalibrasi dashboard menyebut nilai mentah **Jarak sensor**. Status bahaya tetap berasal dari pengirim LoRa; kalibrasi layar tidak mengubah ambang sensor.
8. Biarkan jendela server terbuka selama pemantauan. Setelah tidak menerima paket selama dua detik, dashboard menandai data sebagai lama dan menampilkan toast. Saat paket kembali, dashboard memberi toast pemulihan. Jika interval pengiriman perangkat lebih dari dua detik, minta administrator menyesuaikan `STALE_MS` di `.env` dan mulai ulang server.

## E. Menjalankan simulasi demo

1. Tutup atau biarkan jendela server utama tetap berjalan.
2. Dari folder pemasangan, klik dua kali `demo.bat`.
3. Buka `http://localhost:3001`. Banner **DATA SIMULASI** memastikan pembacaan demo tidak disangka sebagai data receiver. Panel kontrol pada laptop dapat memilih siklus otomatis, Aman, Siaga, Bahaya, Gangguan, atau memutus simulasi.
4. Untuk melihat demo di ponsel, sambungkan ponsel ke `SIAGA-LoRa-AP` dan buka `http://192.168.4.2:3001`. Demo memakai folder `demo\storage`, port `3001`, dan kontrol yang hanya dapat digunakan dari laptop lokal. Demo tidak memakai arsip sensor sungguhan.
5. Hentikan server demo dengan `Ctrl+C` pada jendelanya.

## F. Log, menghentikan sistem, dan memulihkan Wi-Fi

- Log sensor: `C:\SIAGA-LoRa\server\storage`. Buka bagian **Arsip log harian** di dashboard untuk mengunduh JSONL mentah atau CSV. Log demo tersimpan terpisah di `C:\SIAGA-LoRa\demo\storage`.
- Untuk menghentikan server utama, tekan `Ctrl+C` pada jendela `mulai.bat`. Hindari mematikan laptop ketika proses masih sedang menyimpan log.
- Untuk mengembalikan adapter Wi-Fi laptop ke DHCP setelah acara, buka PowerShell Administrator dan jalankan:

  ```powershell
  Set-ExecutionPolicy -Scope Process Bypass
  & "C:\SIAGA-LoRa\windows\atur-jaringan.ps1" -InterfaceAlias "Wi-Fi" -PulihkanDHCP
  ```

  Jika sebelumnya adapter memakai IP manual, pulihkan pengaturan lama melalui Pengaturan Windows setelah menggunakan skrip ini.
- Matikan receiver dan laptop bila pemantauan selesai. Password Wi-Fi yang diketahui pengunjung sebaiknya diganti sebelum acara berikutnya, lalu unggah ulang firmware dari folder pemasangan yang sama.

## G. Pemeriksaan cepat jika tidak berhasil

| Gejala | Yang perlu diperiksa |
|---|---|
| `mulai.bat` menampilkan dependensi tidak tersedia | ZIP belum diekstrak dengan benar; pastikan `node_modules\express\package.json` dan `runtime\node.exe` ada di dalam folder instalasi. |
| Wi-Fi ESP8266 tidak muncul | Periksa daya board, upload firmware, `secrets.h`, kabel, dan Serial Monitor. Periksa bahwa konsol menyebut Wi-Fi AP siap. |
| Ponsel tidak membuka dashboard | Pastikan server berjalan, ponsel dan laptop tersambung ke SSID AP yang sama, laptop beralamat `192.168.4.2`, dan PowerShell jaringan memakai adapter yang benar. |
| Server tidak dapat mulai | Periksa pesan terminal. Pastikan port 3000 tidak digunakan aplikasi lain dan `.env` tidak rusak. |
| Server menjawab `401` | Firmware dan server memakai kunci berbeda. Gunakan berkas `.env` serta `secrets.h` dari satu folder pemasangan, lalu unggah ulang receiver. |
| Toast menyatakan data terhenti | Periksa bahwa receiver menerima paket CRC-valid, catu daya dan antena transmitter/receiver, serta format paket. Nilai sebelumnya tetap diberi tanda data lama. |
| Pembacaan air ditampilkan sebagai `—` | Jarak melampaui acuan kalibrasi, atau sensor mengirim nilai invalid. Periksa posisi pemasangan dan nilai mentah. |
| Wi-Fi laptop tidak mendapat internet | Hal ini normal untuk jaringan perangkat offline. Sambungkan kembali ke jaringan internet biasa setelah pemantauan selesai. |

## Catatan keamanan

`.env` menyimpan `API_KEY`, `SIGNING_KEY`, dan `WIFI_PASSWORD`; jangan kirim atau tayangkan berkas itu. Saat password AP dirotasi, hapus `secrets.h`, jalankan ulang aplikasi untuk membuatnya kembali, lalu unggah firmware baru. Dashboard ditujukan bagi klien yang sudah tersambung ke Wi-Fi privat. HTTP lokal tidak mengenkripsi data dari ujung ke ujung; gunakan gateway TLS yang dikelola dan diuji bila kerahasiaan dari klien Wi-Fi lain diperlukan.
