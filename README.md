# FreshNose
ESP32 + DHT22 GPIO27, MQ135 GPIO34, MQ3 GPIO35, LED hijau18 kuning19 merah23. Monitoring otomatis tanpa Telegram.

## Setup
1. Isi include/secrets.h dengan WiFi 2.4 GHz dan Write API Key baru. Isi THINGSPEAK_ROOT_CA dengan PEM root CA yang memvalidasi sertifikat api.thingspeak.com (misalnya C++ raw string literal R"PEM(... )PEM"). Tanpa CA, upload cloud sengaja dinonaktifkan. Jangan commit secrets.h.
2. Buat channel ThingSpeak publik khusus sensor: field1 suhu, 2 kelembapan, 3 MQ135, 4 MQ3, 5 ID, 6 status (0 belum siap, 1 rendah, 2 sedang, 3 tinggi), 7 uptime detik, 8 validitas bitmask (1 suhu, 2 kelembapan, 4 gas siap). Isi Channel ID di docs/config.js.
3. Pastikan divider tegangan MQ aman sebelum menyalakan. WARMUP 5 menit hanya default uji, bukan pengganti conditioning sesuai datasheet. Ambang 1200/2200 belum terkalibrasi.
4. PlatformIO: pio run; pio run -t upload; pio device monitor. Serial 115200.
5. Website: cd docs; python -m http.server 8000. Buka localhost:8000. GitHub Pages: main /docs.

Sensor dibaca 5 detik, rata-rata 5 sampel valid, status dikonfirmasi 2 kali. Ringkasan 60 detik, antrean RAM 30 paket dikirim tiap minimal 20 detik ketika online. Antrean hilang saat restart; timestamp cloud adalah waktu penerimaan, ID kembali awal saat restart, respons hilang dapat menyebabkan duplikasi. Operasi HTTP dapat menunda sampling. Sesi web lokal tidak mengontrol ESP32. Prediksi belum tersedia. Rotasi credential lama yang pernah terekspos.

Belum diuji pada hardware atau channel asli. Tidak termasuk dokumen repository asli. Salin file ke repository setelah backup dan review.
