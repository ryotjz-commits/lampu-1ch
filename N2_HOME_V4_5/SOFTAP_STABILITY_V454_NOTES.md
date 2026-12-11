# N2 HOME V4.5.5 — SoftAP-First Stability Patch

## Tujuan
Memprioritaskan kestabilan WiFi AP lokal N2-HOME saat HP sedang terhubung langsung ke ESP32.

## Perubahan
0. Jika belum ada kredensial router, ESP32 menggunakan `WIFI_AP` murni (bukan `WIFI_AP_STA`). Pemeriksaan kesehatan AP menerima mode yang sesuai konfigurasi.
1. SoftAP standalone memakai channel awal tetap 6 dan batas 4 klien.
2. Percobaan koneksi STA saat boot ditunda; AP diberi waktu dan prioritas terlebih dahulu.
3. Ketika ada klien terhubung ke SoftAP, firmware menunda percobaan koneksi STA baru. Ini menghindari radio ESP32 melakukan scan/association berulang yang dapat mengganggu AP.
4. Pemindaian WiFi dari dashboard ditolak sementara jika ada klien AP, karena scan 2.4 GHz memindahkan radio melewati channel dan dapat memutus browser.
5. STA yang sudah tersambung tidak diputus; komunikasi cloud tetap berjalan. Penundaan hanya berlaku untuk percobaan koneksi STA baru saat router belum tersambung.

## Batasan teknis
ESP32 menggunakan satu radio 2.4 GHz. Dalam mode AP+STA, jika STA berhasil tersambung ke router, channel AP dapat mengikuti channel router. Karena itu channel 6 hanya menjamin channel awal saat AP berdiri sendiri, bukan channel tetap saat STA aktif.

## Uji perangkat wajib
- Flash firmware dan buka Serial Monitor 115200.
- Pastikan `[N2] AP STARTED` dan IP `192.168.4.1`.
- Sambungkan HP ke N2-HOME, buka dashboard dan biarkan 10 menit.
- Pastikan HP tidak mengalami reconnect berulang.
- Dengan HP tetap tersambung, pastikan log retry STA berhenti sampai klien AP terputus.
- Uji kontrol relay lokal dan API `/api/state`.
- Untuk scan WiFi, putuskan HP dari AP dahulu, jalankan scan, lalu sambungkan kembali.

Belum dikompilasi atau diuji pada perangkat fisik dalam sesi ini. Jika AP masih putus-sambung setelah patch, periksa suplai 5V, kabel USB, regulator, antena, reset/brownout, dan log Serial.
