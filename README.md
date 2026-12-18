# FreshNose

FreshNose adalah proyek pemantauan kondisi buah pisang berbasis
*Electronic Nose* menggunakan ESP32. Sistem membaca suhu dan kelembapan
dari DHT22 serta nilai gas dari MQ-135 dan MQ-3, mengirimkan ringkasan
ke ThingSpeak, dan menampilkan grafik serta riwayat melalui dashboard web.

> [!WARNING]
> Ambang ADC dan klasifikasi pada proyek ini masih bersifat sementara.
> Klasifikasi tidak merupakan hasil analisis ilmiah atau jaminan keamanan
> dan kelayakan konsumsi buah.

## Daftar Isi

- [Fitur](#fitur)
- [Arsitektur Sistem](#arsitektur-sistem)
- [Hardware](#hardware)
- [Wiring](#wiring)
- [Struktur Repository](#struktur-repository)
- [Konfigurasi Cepat](#konfigurasi-cepat)
- [ThingSpeak](#thingspeak)
- [Build dan Upload Firmware](#build-dan-upload-firmware)
- [Menjalankan Dashboard](#menjalankan-dashboard)
- [Logika Status](#logika-status)
- [Data dan Perilaku Offline](#data-dan-perilaku-offline)
- [Testing](#testing)
- [Troubleshooting](#troubleshooting)
- [Catatan Keamanan dan Pengembangan](#catatan-keamanan-dan-pengembangan)

## Fitur

**Firmware ESP32**

- Membaca DHT22 setiap 5 detik.
- Membaca MQ-135 dan MQ-3 melalui ADC ESP32 12-bit.
- Menggunakan lima pembacaan sensor terakhir untuk menghitung rata-rata.
- Mengonfirmasi perubahan status melalui dua observasi berturut-turut.
- Menampilkan status lewat LED hijau, kuning, dan merah.
- Mengirim ringkasan ke ThingSpeak setiap 30 detik.
- Menyimpan maksimal 30 ringkasan dalam antrean RAM saat offline.
- Mencoba mengirim ulang antrean setiap 16 detik setelah koneksi pulih.
- Menunggu sinkronisasi waktu NTP sebelum pengiriman HTTPS.

**Dashboard web**

- Memuat data dari ThingSpeak API.
- Menampilkan pembacaan terbaru dan status klasifikasi.
- Menampilkan grafik gas serta suhu dan kelembapan.
- Menyediakan riwayat 15, 50, atau 100 data.
- Menghitung status secara lokal pada riwayat web.
- Menyimpan sesi pemantauan lokal melalui `localStorage`.
- Mengekspor riwayat ke file CSV.
- Memperbarui data setiap 15 detik secara default.

## Arsitektur Sistem

```text
DHT22 + MQ-135 + MQ-3
          |
          v
    ESP32 Firmware
  baca / rata-rata / status
          |
          | HTTPS
          v
        ThingSpeak
          |
          | JSON REST API
          v
      Dashboard web
```

ESP32 mengirim kelima field berikut ke ThingSpeak:

| Field | Sumber |
|---|---|
| `field1` | Suhu rata-rata DHT22 (`°C`) |
| `field2` | Kelembapan rata-rata DHT22 (`%`) |
| `field3` | Rata-rata ADC MQ-135 |
| `field4` | Rata-rata ADC MQ-3 |
| `field5` | ID pengukuran internal ESP32 |

Status tidak dikirim sebagai field terpisah. Status pada dashboard dihitung
ulang oleh `docs/script.js` dari nilai `field3` dan `field4`.

## Hardware

### Komponen

- ESP32 DOIT DEVKIT V1
- Sensor DHT22
- Sensor MQ-135
- Sensor MQ-3
- 1 LED hijau
- 1 LED kuning
- 1 LED merah
- 3 resistor LED, disarankan 220–330 ohm
- Breadboard dan kabel jumper
- Kabel USB untuk ESP32

> MQ-135 dan MQ-3 adalah sensor pemanas. Berikan masa pemanasan sesuai
> modul dan lakukan kalibrasi sebelum memperoleh data percobaan. Tegangan
> pin sensor, modul, dan ESP32 harus diperiksa agar tidak melebihi
> toleransi ESP32.

## Wiring

| Komponen | ESP32 |
|---|---|
| DHT22 `DATA` | GPIO 27 |
| DHT22 `VCC` | 3.3 V atau tegangan yang didukung modul |
| DHT22 `GND` | GND |
| MQ-135 `AO` | GPIO 34 |
| MQ-3 `AO` | GPIO 35 |
| LED hijau | GPIO 18 melalui resistor |
| LED kuning | GPIO 19 melalui resistor |
| LED merah | GPIO 23 melalui resistor |
| Katoda LED | GND |
| Daya modul sensor | Sesuai spesifikasi modul |

GPIO 34 dan GPIO 35 adalah pin ADC input. Rangkaian ini tidak menggunakan
GPIO ADC2, sehingga penggunaan Wi-Fi tidak bersaing dengan ADC2.

Wiring LED diasumsikan dengan konfigurasi LED aktif-tinggi:

```text
GPIO ---- resistor ---- kaki anoda LED
                         kaki katoda ---- GND
```

## Struktur Repository

```text
FreshNosse/
├── src/
│   └── main.cpp                 # Firmware sensor, Wi-Fi, status, dan ThingSpeak
├── include/
│   ├── secrets.h                # Kredensial lokal; diabaikan Git
│   ├── secrets.h.example        # Template kredensial
│   └── README
├── docs/
│   ├── index.html               # Struktur dashboard
│   ├── style.css                # Styling dashboard
│   ├── script.js                # ThingSpeak API, grafik, CSV, dan status
│   └── config.js                # Channel dan interval dashboard
├── test/
│   └── README                   # Penjelasan PlatformIO Test Runner
├── platformio.ini               # Board, framework, dan dependency
├── .gitignore
└── README.md
```

## Konfigurasi Cepat

### 1. Siapkan kredensial lokal

Salin template:

**PowerShell**

```powershell
Copy-Item include/secrets.h.example include/secrets.h
```

**Linux/macOS**

```sh
cp include/secrets.h.example include/secrets.h
```

Isi `include/secrets.h`:

```cpp
#pragma once

#define WIFI_SSID "nama_wifi"
#define WIFI_PASSWORD "password_wifi"
#define THINGSPEAK_API_KEY "write_api_key_thingspeak"
```

File `include/secrets.h` telah diabaikan oleh `.gitignore`. Jangan commit
kredensial apa pun ke repository.

### 2. Konfigurasi PlatformIO

[platformio.ini](platformio.ini) menggunakan:

- Platform: Espressif32
- Board: `esp32doit-devkit-v1`
- Framework: Arduino
- Serial monitor: 115200 baud
- Library:
  - DHT sensor library
  - Adafruit Unified Sensor

Dependency diinstal otomatis saat build.

## ThingSpeak

1. Buat satu channel ThingSpeak.
2. Aktifkan lima field sesuai tabel pada bagian
   [Arsitektur Sistem](#arsitektur-sistem).
3. Salin **Write API Key** channel ke `THINGSPEAK_API_KEY`.
4. Salin **Channel ID** ke `docs/config.js`.

Contoh `docs/config.js`:

```js
const CONFIG = {
  channel: 'GANTI_DENGAN_CHANNEL_ID',
  refresh: 15000
};
```

Channel yang dibaca dashboard harus dapat diambil secara publik, atau
dashboard perlu dikembangkan untuk menggunakan Read API Key.

Firmware mengirim URL berikut ke ThingSpeak:

```text
https://api.thingspeak.com/update
  ?api_key=THINGSPEAK_WRITE_API_KEY
  &field1=SUHU
  &field2=KELEMBAPAN
  &field3=MQ135
  &field4=MQ3
  &field5=ID_PENGUKURAN
```

Format respons harus berupa angka entry ThingSpeak. HTTP status `200`
dan respons numerik dibutuhkan agar firmware menandai data berhasil
dikirim.

## Build dan Upload Firmware

### Menggunakan PlatformIO IDE

1. Buka folder repository sebagai project PlatformIO.
2. Pastikan board ESP32 terhubung melalui USB.
3. Pilih environment `esp32doit-devkit-v1`.
4. Jalankan **PlatformIO: Build**.
5. Jalankan **PlatformIO: Upload**.
6. Buka Serial Monitor pada 115200 baud.

### Menggunakan PlatformIO CLI

```powershell
pio run
pio run --target upload
pio device monitor --baud 115200
```

Untuk memuat ulang perubahan setelah upload, tekan tombol reset ESP32 jika
tidak melakukan reset otomatis.

## Menjalankan Dashboard

Dashboard berada di folder `docs` dan dapat dijalankan dengan server statis.

Contoh dengan Python:

```powershell
python -m http.server 8000 --directory docs
```

Buka:

```text
http://localhost:8000
```

Untuk menguji dari perangkat lain dalam jaringan lokal, gunakan alamat IP
komputer server, misalnya `http://192.168.1.10:8000`. ThingSpeak dan Chart.js
tetap membutuhkan akses internet.

Dashboard juga dapat dipublikasikan melalui GitHub Pages dengan memilih
folder `docs` sebagai source deployment pada pengaturan repository.

Fitur dashboard:

- Pembacaan terbaru pada kartu metrik.
- Kartu status dengan warna hijau, kuning, merah, atau abu-abu.
- Grafik MQ-135 dan MQ-3 dari 0–4095 ADC.
- Grafik suhu dan kelembapan.
- Riwayat hasil pengukuran.
- Tombol refresh dan ekspor CSV.
- Sesi pemantauan lokal yang tidak memengaruhi data ThingSpeak.

## Logika Status

Nilai rata-rata sensor diklasifikasikan menggunakan ambang sementara:

| Kondisi | Kriteria |
|---|---|
| Segar | `MQ-135 < 1200` dan `MQ-3 < 1200` |
| Kualitas mulai menurun | Salah satu sensor mencapai `1200–2199` |
| Segera diperiksa/dikonsumsi | Salah satu sensor mencapai `2200` atau lebih |

Nilai valid dibatasi sebagai berikut:

- Suhu DHT22: `0–60 °C`
- Kelembapan DHT22: `0–100 %`
- Nilai MQ-135 dan MQ-3: lebih besar atau sama dengan `0`

Perubahan status memerlukan dua pembacaan valid berturut-turut dengan
klasifikasi yang sama. Ini diterapkan baik pada firmware maupun saat
dashboard merekonstruksi riwayat.

Dashboard menganggap status terbaru tidak valid jika salah satu pembacaan
suhu, kelembapan, atau nilai ADC berada di luar rentang tersebut.

> Kalibrasi laboratorium dan data referensi diperlukan sebelum ambang ini
> digunakan untuk keputusan nyata mengenai mutu atau keamanan buah.

## Data dan Perilaku Offline

1. Sensor dibaca setiap 5 detik.
2. Rata-rata dihitung dari lima sampel terakhir.
3. Ringkasan dimasukkan ke antrean setiap 30 detik jika data valid.
4. Saat Wi-Fi terputus atau pengiriman gagal, ringkasan tetap disimpan
   dalam antrean RAM.
5. Antrean maksimal menyimpan 30 ringkasan.
6. Jika antrean penuh, ringkasan terlama dibuang.
7. ESP32 mencoba Wi-Fi ulang setiap 15 detik.
8. Setelah Wi-Fi pulih, sinkronisasi NTP dimulai secara non-blocking.
9. Antrean baru dikirim setelah waktu sistem valid dan satu data dapat
   dikirim setiap 16 detik.
10. Antrean hanya dilepas setelah ThingSpeak memberikan entry ID numerik
    yang valid.

Antrean bersifat sementara dan tidak disimpan ke flash atau kartu SD.
Data yang belum dikirim dapat hilang setelah ESP32 restart atau mati.

Pada startup:

- Ketiga LED menyala selama 800 ms.
- LED kuning berkedip saat data sensor belum valid.
- LED hijau menyala untuk status segar.
- LED kuning menyala untuk status menurun.
- LED merah menyala untuk status segera diperiksa/dikonsumsi.

## Testing

Saat ini repository belum memiliki unit test PlatformIO. Folder `test`
hanya berisi README bawaan PlatformIO.

`pio test` dapat digunakan setelah test di folder `test` ditambahkan,
misalnya:

```text
test/
└── test_status/
    └── test_status.cpp
```

Uji manual minimum sebelum push atau demonstrasi:

- ESP32 berhasil terkoneksi ke Wi-Fi.
- Serial Monitor berjalan pada 115200 baud.
- Ketiga LED menyala saat startup.
- Pembacaan DHT22, MQ-135, dan MQ-3 tampil di Serial Monitor.
- Data tidak valid menghasilkan log sensor dan LED kuning berkedip.
- Data valid menghasilkan satu baris sensor baru setiap 5 detik.
- Ringkasan baru muncul pada ThingSpeak setiap 30 detik.
- Lima field ThingSpeak terisi sesuai nilai sensor.
- ID pengukuran bertambah dan tidak dikirim ulang sebagai duplikat.
- Pemutusan Wi-Fi menyimpan ringkasan ke antrean.
- Setelah Wi-Fi pulih, antrean dikirim kembali satu per satu.
- Dashboard menampilkan data terbaru pada port 8000.
- Tombol refresh, perubahan limit riwayat, dan ekspor CSV berfungsi.

## Troubleshooting

### PlatformIO tidak mengenali ESP32

- Pilih port serial yang benar pada PlatformIO IDE.
- Pasang kabel data, bukan kabel charge-only.
- Tekan dan tahan BOOT pada ESP32 saat proses upload jika board meminta
  mode download manual.
- Periksa bahwa environment adalah `esp32doit-devkit-v1`.

### Wi-Fi tidak tersambung

- Pastikan `WIFI_SSID` dan `WIFI_PASSWORD` benar.
- Pastikan jaringan menyediakan frekuensi yang didukung ESP32.
- Periksa jarak ESP32 terhadap access point.
- Baca log `[WIFI]` pada Serial Monitor.
- ESP32 mencoba reconnect setiap 15 detik.

### DHT22 selalu tidak valid

- Periksa pin data pada GPIO 27.
- Periksa tegangan dan ground sensor.
- Pastikan kabel tidak longgar atau terlalu panjang.
- Perhatikan delay pembacaan sensor dan pencantuman resistor pull-up jika
  modul memerlukan.

### Nilai MQ-135 atau MQ-3 tidak wajar

- Berikan masa pemanasan sensor.
- Periksa tegangan analog tidak melebihi level ESP32.
- Gunakan GPIO 34 atau 35 untuk output analog.
- Hindari menyimpulkan hasil secara mutlak sebelum kalibrasi.

### ThingSpeak menolak atau tidak menerima data

- Periksa `THINGSPEAK_API_KEY`.
- Pastikan channel memiliki lima field dengan nama dan urutan yang sesuai.
- Pastikan sinkronisasi NTP berhasil karena HTTP menggunakan certificate
  bundle bawaan ESP32.
- Periksa log `[THINGSPEAK]` untuk HTTP status dan respons.
- Cek limit update channel dan konektivitas internet.

### Antrean tidak dikirim

- Pastikan Wi-Fi sudah menyatakan status terhubung.
- Pastikan sinkronisasi NTP sudah selesai.
- Periksa apakah antrean berisi data melalui log Serial.
- Pastikan antrean belum mencapai batas penuh atau restart ESP32.

### Dashboard tidak menampilkan data

- Pastikan `docs/config.js` berisi Channel ID yang benar.
- Pastikan channel dapat diakses publik.
- Pastikan server dijalankan pada folder `docs`.
- Buka console browser untuk membaca error jaringan atau Chart.js.
- Tekan tombol **Refresh data**.
- Periksa apakah koneksi internet dapat mengakses ThingSpeak dan CDN Chart.js.

## Catatan Keamanan dan Pengembangan

- Jangan commit `include/secrets.h`.
- Jangan membagikan Write API Key atau Read API Key.
- Gunakan nilai ADC, kalibrasi, dan data referensi yang terpisah untuk
  pengembangan model prediksi.
- Jangan menyebut status sebagai penilaian keamanan pangan sebelum validasi
  laboratoris.
- Pengambilan data perlu mencatat varietas pisang, suhu ruangan, kelembapan
  ruangan, posisi sensor, lama pemanasan, dan waktu pengamatan.
- Sebelum push ke repository publik, pastikan:
  - tidak ada kredensial atau API key tersimpan;
  - Channel ID yang dipublikasikan memang ditujukan untuk publik;
  - README dan screenshot sesuai implementasi terbaru;
  - hasil build dan pengujian manual dicatat.
