# BeeRAR

Pengelola arsip desktop berbasis **Qt 6 (C++17)** dan **libarchive**, dengan tampilan bergaya Material You (tema terang, aksen madu).

![BeeRAR Screenshot](screenshots/beerar.png)

## Fitur

**Membuka dan mengekstrak** — ZIP, 7-Zip, **RAR/RAR5**, TAR (gz, bz2, xz, zst), ISO, CAB, LZH, CPIO, XAR, dan format lain yang didukung libarchive.

**Membuat arsip** — ZIP, 7-Zip, TAR.GZ, TAR.BZ2, TAR.XZ, TAR.ZST, TAR; lima tingkat kompresi (simpan saja sampai maksimum); **password AES-256 untuk ZIP**; opsi hapus berkas asli setelah arsip berhasil dibuat.

**Mengelola isi arsip** — tambah berkas/folder (ke folder mana pun di dalam arsip), hapus, ganti berkas bernama sama, tes keutuhan (CRC), info arsip (rasio kompresi, jumlah berkas, dll).

**Kenyamanan** — drag & drop (buka arsip, atau buat/tambah arsip dari berkas), cari di seluruh isi arsip, breadcrumb, klik dua kali untuk membuka berkas (diekstrak ke folder sementara), progress dengan kecepatan dan sisa waktu, tombol batal, daftar arsip terbaru, empat pilihan jika berkas sudah ada (lewati / timpa / nama baru / hanya yang lebih baru).

**Baris perintah**

```
BeeRAR arsip.zip                    # buka arsip
BeeRAR --add berkas1 folder2        # dialog "Buat arsip" dengan berkas terisi
BeeRAR --extract-here a.zip b.7z    # ekstrak di samping arsip, lalu keluar
BeeRAR --extract-to-folder a.zip    # ekstrak ke subfolder bernama arsip, lalu keluar
```

`--extract-here` bersifat cerdas: bila arsip punya banyak item di akar, hasilnya otomatis ditaruh di subfolder agar folder tidak berantakan. Berkas yang sudah ada tidak pernah ditimpa (diberi nama baru). `packaging/beerar.desktop` sudah menyertakan aksi-aksi ini untuk file manager Linux.

## Batasan

- **Tidak bisa membuat .rar.** Format RAR bersifat milik RARLAB; BeeRAR dapat membukanya, tetapi membuatnya hanya diizinkan lewat perangkat lunak RARLAB.
- RAR yang terenkripsi dan 7-Zip yang terenkripsi tidak didukung libarchive; ZIP berpassword (ZipCrypto dan AES) dapat dibuka.
- Password hanya tersedia saat membuat ZIP; nama berkas di dalam ZIP tetap terlihat.
- Tidak ada arsip multi-bagian (split), recovery record, atau SFX. Libarchive tidak menyediakannya.
- Format yang hanya bisa dibaca (RAR, ISO, CAB, …) tidak dapat ditambah/dihapus isinya. Tambah/hapus pada ZIP, 7-Zip, dan TAR dilakukan dengan menulis ulang arsip (aman: ditulis ke berkas sementara, baru menggantikan arsip lama bila berhasil), jadi butuh ruang disk sebesar arsip.

## Build

### Linux (Debian/Ubuntu)

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-svg-dev libarchive-dev
cmake -S . -B build -G Ninja
cmake --build build
./build/BeeRAR
sudo cmake --install build      # opsional: menu aplikasi + ikon
```

Butuh Qt ≥ 6.4 (modul Widgets, Concurrent, Svg) dan libarchive ≥ 3.4. Pastikan libarchive dibangun dengan dukungan zlib, bzip2, lzma, zstd, dan pustaka kripto (OpenSSL/mbedTLS/nettle) agar semua fitur di atas aktif; paket distro biasanya sudah lengkap.

### Windows

Belum diuji di Windows, tetapi kode sudah memakai jalur API Windows (nama berkas wide-char). Paling mudah dengan vcpkg:

```
vcpkg install libarchive[bzip2,lzma,zstd,openssl]:x64-windows   # nama fitur bisa berbeda antar versi vcpkg
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -DCMAKE_PREFIX_PATH=<path Qt6>
cmake --build build --config Release
windeployqt build/Release/BeeRAR.exe
```

## Tes

```bash
cmake -S . -B build -DBEERAR_BUILD_TESTS=ON && cmake --build build
./build/engine_test /tmp/beerar_work        # mesin arsip: semua format, password, tambah/hapus, path traversal, pembatalan
QT_QPA_PLATFORM=offscreen ./build/gui_flow arsip.zip arsip-berpassword.zip /tmp/beerar_flow
```

`engine_test` membutuhkan `zip`, `unzip`, `7z`, `tar`, dan `python3` untuk uji interoperabilitas.

## Struktur

| Berkas | Isi |
|---|---|
| `src/ArchiveEngine.*` | Seluruh logika arsip (list, ekstrak, buat, tes, ubah) di atas libarchive; tanpa GUI |
| `src/TaskRunner.*` | Menjalankan pekerjaan di thread latar, progress, pembatalan |
| `src/ArchiveModel.*` | Model tabel satu folder arsip + pengurutan (folder di atas) |
| `src/MainWindow.*` | Jendela utama, aksi, drag & drop, mode baris perintah |
| `src/Dialogs.*`, `ProgressDialog.*`, `BreadcrumbBar.*` | Dialog buat/ekstrak, progress, breadcrumb |
| `src/Theme.*` | Palet Material You, stylesheet, ikon SVG berwarna |

## Lisensi

GPL-3.0-or-later
