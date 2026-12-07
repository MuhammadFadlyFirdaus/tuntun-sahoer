# Pipeline model kamera: dataset, Edge Impulse, kalibrasi lapangan

Kamera hanya mengklasifikasikan **4 kelas**: `human`, `stairs_up`, `stairs_down`, `clear`. Rintangan umum, objek yang mendekat cepat, dan drop-off/lubang tetap ditangani **sensor ultrasonik** (core 0). Peringatan ultrasonik selalu memotong pengumuman kamera.

| Kelas | Diucapkan | Prioritas |
|---|---|---|
| `stairs_down` | "tangga turun" | 1 (paling berbahaya) |
| `stairs_up` | "tangga naik" | 2 |
| `human` | "orang" | 3 |
| `clear` | tidak diucapkan | – |

Aturan di firmware (`src/config.h`):
- **Diumumkan** kalau probabilitas ≥ **0,7** pada **3 frame berturut-turut**. Kelas yang sama tidak diulang dalam 5 detik.
- **Tombol (Force Scan)**: kelas teratas dengan probabilitas ≥ **0,5**, ditambah jarak ("orang, satu koma dua meter"). Kalau kelas teratas `clear` atau semua probabilitas < 0,5, jawabannya "tidak ada apa-apa".
- Kalau mau lebih cepat, ubah `ANNOUNCE_FRAMES` ke 2. Akibatnya alarm palsu sedikit lebih banyak.

---

## 1. Kumpulkan data

### a. Unduh dari Roboflow Universe (format **COCO JSON**)

| Kelas | Dataset | Yang diambil |
|---|---|---|
| `human` | `hanyang-university-q2flw/-indoor-person` | gambar orang, sudut sejajar mata/dada, jarak dekat–menengah (1–3 m) |
| `stairs_up` | `escalatorstairsdetection/escalator-stairs` | label `upstair`, **tanpa eskalator** |
| `stairs_down` | `escalatorstairsdetection/escalator-stairs` | label `downstair`, **tanpa eskalator** |
| `clear` | `sidewalk/sidewalk-segmentation` | gambar **tanpa manusia dan tangga** |

Di setiap halaman dataset: **Download Dataset → Format: COCO JSON → Download zip**, lalu ekstrak.

### b. Foto asli dari ESP32-CAM (minimal 20–30% per kelas)

Pakai build debugger (`pio run -e esp32cam-debug -t upload`), lalu buka http://192.168.4.1 di HP.

1. Pasang alat seperti saat dipakai: setinggi dada, kamera lurus ke depan.
2. Di bagian **Collect training photos**, tekan tombol kelas yang sesuai. File tersimpan sebagai `stairs_down.<waktu>.jpg` dan seterusnya.
3. Target per kelas: **70–90 foto**, supaya sekitar 25% dari 280.

| Kelas | Yang difoto |
|---|---|
| `human` | 1–3 m di depan; berdiri, berjalan menjauh/mendekat, menyamping; orang berbeda, baju berbeda |
| `stairs_up` | dari bawah tangga, 0,5–3 m sebelum anak tangga pertama; tangga dalam/luar ruangan, berpagar/tidak, terang/gelap |
| `stairs_down` | dari atas tangga, berdiri 0,5–2 m sebelum tepi; ini kelas paling penting, ambil paling banyak variasi |
| `clear` | lantai keramik, paving block, trotoar lokal, lorong, tembok, parkiran; siang, malam, lampu neon |

Tips: tunggu 1 detik setelah bergerak sebelum menekan tombol (gambar blur merusak data). Variasikan tempat, jangan 50 foto di satu tangga yang sama.

### c. Sortir dan seimbangkan otomatis

```bash
python3 -I tools/dataset/prepare_dataset.py \
  --human  ~/Downloads/indoor-person \
  --stairs ~/Downloads/escalator-stairs \
  --clear  ~/Downloads/sidewalk-segmentation \
  --esp32  ~/Downloads/esp32-photos \
  --out    ~/Downloads/tuntun-dataset
```

Skrip ini:
- **human**: hanya menyimpan gambar dengan kotak orang setinggi 35–95% tinggi gambar (perkiraan jarak 1–3 m). Bisa diubah dengan `--human-min-height` / `--human-max-height`.
- **stairs**: memisahkan `upstair` dan `downstair`, lalu membuang gambar yang ada eskalatornya atau yang berisi keduanya.
- **clear**: membuang gambar yang punya label orang/tangga (`--clear-exclude`).
- Menyeimbangkan ke **280 per kelas** (`--per-class`), mendahulukan foto ESP32-CAM, lalu membagi **80/20** per kelas *dan* per sumber, supaya data test juga berisi foto asli.
- Menulis `report.md` berisi jumlah per kelas dan peringatan (misalnya "foto ESP32-CAM kurang dari 25%").

### d. Cek manual (wajib, ±20 menit)

Buka folder `training/` dan `testing/` sebagai grid gambar:
- `human`: hapus sudut CCTV dari atas, kerumunan jauh, orang yang terpotong sampai tidak dikenali.
- `stairs_*`: hapus eskalator yang lolos, ramp, dan gambar yang arah naik/turunnya tidak jelas.
- `clear`: hapus yang ada orang, tangga, atau tepi trotoar/lubang di tengah.
- Setelah menghapus, jalankan ulang skrip kalau keseimbangan kelas jadi berantakan (selisih > 10%).

## 2. Edge Impulse Studio

1. **Buat proyek** bernama `tuntun-sahoer`. Nama header export mengikuti nama proyek, dan firmware mencari `tuntun-sahoer_inferencing.h`.
2. **Upload**:
   ```bash
   npm install -g edge-impulse-cli
   edge-impulse-uploader --category training ~/Downloads/tuntun-dataset/training/*
   edge-impulse-uploader --category testing  ~/Downloads/tuntun-dataset/testing/*
   ```
   Label diambil dari nama file sebelum titik pertama (`human.web_0001.jpg` → `human`).
3. **Create impulse**:
   - Image data: **96 × 96**, resize mode **Fit shortest axis**
   - Processing block: **Image**, color depth **Grayscale**
   - Learning block: **Transfer Learning (Images)**
4. **Transfer learning**:
   - Model: **MobileNetV2 96x96 0.35**. Pakai **0.1** kalau inferensi > 600 ms atau memori tidak cukup.
   - Epochs 30–50, learning rate 0.0005, **data augmentation ON**, final dense layer 16–32 neuron, dropout 0.1–0.2.
5. **Cek hasil** di *Model testing*:
   - Lihat confusion matrix. Yang terpenting: **`stairs_down` jangan tertukar dengan `clear`** (bahaya terlewat).
   - Target akurasi test ≥ 85%, dan recall `stairs_down` ≥ 90%.
   - Kalau `clear` sering terbaca sebagai `stairs_*` (alarm palsu), tambah foto `clear` asli dari lantai bergaris (paving, keramik bergaris).
6. **Deployment → Arduino library**, optimisasi **Quantized (int8)**, lalu Build. Ekstrak zip ke `lib/` sehingga ada `lib/tuntun-sahoer_inferencing/`.
7. `pio run -e esp32cam-debug -t upload`. Log boot harus menunjukkan `model ready: 96x96 classifier, 4 labels`.

Kalau firmware gagal compile dengan pesan "expects an Edge Impulse image CLASSIFICATION model", berarti yang di-export masih model object detection lama. Hapus folder lama di `lib/`.

## 3. Kalibrasi lapangan

### Sensor ultrasonik (pasang dulu, sebelum menguji kamera)

1. **Pasang setinggi dada, miring 35–40° ke bawah.** Pada kemiringan 15–20°, lantai berada di 4–5 m, di luar jangkauan HC-SR04, sehingga muncul "awas, turunan" palsu dan "jarak tidak terbaca".
2. Nyalakan sambil berdiri menghadap lantai kosong. Tunggu "siap" (±2 detik).
3. Di debugger, cek:
   - **Floor** ≈ 1,8–2,3 m
   - **Distance** stabil (±5 cm) saat diam
   - **Sensor cycle** ≤ 50 ms
   - Strip hijau "Clear"
4. Tekan **Record 20 seconds** sambil berdiri diam. Hasil yang baik:
   - *No echo* < 2%
   - *Noisy pulses* < 2%
   - *Big jumps* 0–1
   - *Hazard time* hampir semuanya `none`
5. Uji:
   - Tangan di 1 m: bip pelan. Di 0,3 m: bip cepat.
   - Berjalan biasa ke tembok: bip halangan, **tanpa** bip "cepat".
   - Berdiri di tepi tangga turun: "awas, turunan".

Kalau *No echo* atau *Noisy pulses* tinggi: periksa pembagi tegangan ECHO, jauhkan kabel ECHO dari kabel speaker, dan pastikan sensor mendapat 5 V penuh (kapasitor 470–1000 µF dekat amplifier).

### Kamera

1. Dengan debugger terbuka, berjalan di rute nyata. Perhatikan batang probabilitas.
2. Catat setiap kesalahan, lalu ambil fotonya dengan tombol kelas yang **benar**:
   - Alarm palsu, misalnya paving terbaca `stairs_down`: foto di tempat itu sebagai `clear`.
   - Terlewat, misalnya tangga tidak terdeteksi: foto tangga itu sebagai `stairs_*`.
3. Tambahkan foto-foto itu ke `--esp32`, jalankan ulang skrip, upload, latih ulang. Dua sampai tiga putaran seperti ini biasanya memberi peningkatan terbesar.
4. Atur ambang di `src/config.h` hanya setelah data diperbaiki:
   - `ANNOUNCE_MIN_CONF` (0,7) naik → alarm palsu berkurang, tapi lebih lambat mengenali.
   - `ANNOUNCE_FRAMES` (3) turun ke 2 → lebih cepat, tapi alarm palsu lebih banyak.
   - `FORCE_SCAN_MIN_CONF` (0,5).

### Uji dengan pengguna

Uji dengan pengguna tunanetra didampingi pendamping, di rute yang dikenal, sebelum dipakai mandiri. Alat ini **tambahan**, bukan pengganti tongkat atau pendamping.
