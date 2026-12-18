#pragma once

#include <QString>

namespace Bee {

// Ukuran berkas yang mudah dibaca (basis 1024), mis. "3,4 MB".
QString formatSize(qint64 bytes);

// Durasi dalam detik -> "1 j 05 m" / "3 m 12 d" / "8 d".
QString formatDuration(qint64 seconds);

// Pastikan locale proses (LC_CTYPE) berbasis UTF-8 agar libarchive dapat mengonversi nama berkas
// non-ASCII. Mengembalikan false bila tidak ada locale UTF-8 yang tersedia. (No-op di Windows.)
bool ensureUtf8Locale();

} // namespace Bee
