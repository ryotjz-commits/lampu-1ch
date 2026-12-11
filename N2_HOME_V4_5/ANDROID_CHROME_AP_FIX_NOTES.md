# N2 HOME V4.5.2 — Android Chrome AP Fix Notes

## Gejala yang ditangani
- Dashboard diakses melalui SoftAP ESP32 (`192.168.4.1`).
- Status header tertahan pada `MENGHUBUNGKAN...`.
- Navigasi bawah tidak merespons sentuhan.

## Perubahan
1. Navigasi tab utama diubah menjadi inisialisasi langsung (tidak bergantung pada event `DOMContentLoaded`) dan click delegation fase capture.
2. Ditambahkan validasi bahwa setiap `data-tab` memiliki panel tujuan.
3. Ditambahkan prioritas sentuh untuk `.main-tabs` pada Android Chrome (`pointer-events`, `touch-action`, dan z-index tinggi).
4. Ditambahkan pemeriksa `/api/state` independen setiap 5 detik dengan timeout 3,5 detik. Status membedakan ESP32 lokal dari koneksi WiFi router/Blynk.
5. Pemeriksa lokal sengaja tidak memakai `navigator.onLine`, karena HP yang tersambung ke SoftAP tanpa internet dapat dilaporkan offline oleh browser.

## Validasi yang dilakukan
- Seluruh 7 blok JavaScript di dashboard diekstrak dan lolos `node --check` sebelum patch.
- Blok JavaScript hasil patch diekstrak ulang dan lolos pemeriksaan sintaks Node.js.
- Endpoint `/api/state` diperiksa: menghasilkan JSON dengan array `channels` empat elemen, sesuai kontrak dashboard.

## Belum diverifikasi
Belum ada kompilasi Arduino/ESP32 atau pengujian perangkat fisik dalam sesi ini. Patch harus diuji pada ESP32 dan Chrome Android.

## Uji setelah flash
1. Hubungkan HP ke WiFi N2 HOME dan buka `http://192.168.4.1/` (bukan HTTPS).
2. Header harus berubah menjadi `ESP32 LOKAL ONLINE` jika `/api/state` merespons.
3. Sentuh Perangkat, Jadwal, dan Sistem; panel harus berganti.
4. Matikan internet/router: navigasi dan kontrol lokal harus tetap bekerja.
5. Jika header menampilkan `ESP32 TIDAK MERESPONS`, buka langsung `http://192.168.4.1/api/state`; hasil yang benar adalah JSON.
