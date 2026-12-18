#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>

namespace Bee {

// Satu entri di dalam arsip.
struct ArchiveEntry {
    QString path;            // dinormalisasi: pemisah '/', tanpa '/' di awal/akhir
    bool isDir = false;
    bool isSymlink = false;
    bool encrypted = false;
    qint64 size = 0;
    QDateTime modified;
    quint32 mode = 0;
};

enum class Format { Zip, SevenZip, Tar, TarGz, TarBz2, TarXz, TarZst, Rar };

struct ArchiveInfo {
    QString format;          // contoh: "ZIP", "7-Zip", "RAR5"
    QString detail;          // contoh: "ZIP 2.0 (deflate)"
    QString compression;     // filter luar (gzip/xz/...), kosong bila tidak ada
    qint64 archiveSize = 0;
    qint64 totalSize = 0;    // total ukuran tak terkompresi
    int fileCount = 0;
    int dirCount = 0;
    bool encrypted = false;
    bool writable = false;   // bisa ditambah/dihapus isinya
    Format writeFormat = Format::Zip;
    QDateTime modified;
};

enum class OverwriteMode { Overwrite, Skip, Rename, UpdateNewer };

struct Result {
    bool ok = true;
    bool canceled = false;
    bool needsPassword = false;
    bool wrongPassword = false;
    QString error;
    QStringList warnings;
    int processed = 0;
    int skipped = 0;
};

// done/total dalam byte (total = 0 berarti tidak diketahui), current = nama berkas.
using ProgressFn = std::function<void(qint64 done, qint64 total, const QString &current)>;
using CancelFlag = std::atomic_bool;

struct ExtractOptions {
    QString archivePath;
    QString password;
    QString destDir;
    QStringList selection;           // path entri (dinormalisasi); kosong = semua
    OverwriteMode overwrite = OverwriteMode::Skip;
    bool keepPaths = true;           // false = semua berkas ditaruh rata di destDir
    qint64 totalBytes = 0;
};

struct CreateOptions {
    QString outputPath;
    Format format = Format::Zip;
    int level = 6;                   // 0 (simpan) .. 9 (maksimum)
    QString password;                // ZIP dan RAR
    QStringList inputs;              // path absolut berkas/folder
};

struct ModifyOptions {
    QString archivePath;
    QString password;
    Format format = Format::Zip;
    bool encrypt = false;            // arsip ZIP berenkripsi: tulis ulang dengan password
    QStringList removePaths;         // path entri yang dihapus (folder = beserta isinya)
    QStringList addInputs;           // path absolut berkas/folder yang ditambahkan
    QString prefix;                  // folder tujuan di dalam arsip ("" = akar)
    int level = 6;
    qint64 existingBytes = 0;        // perkiraan total isi lama (untuk progress)
};

class ArchiveEngine {
public:
    static Result list(const QString &archivePath, const QString &password,
                       QVector<ArchiveEntry> &entries, ArchiveInfo &info,
                       const ProgressFn &progress, const CancelFlag &cancel);

    static Result extract(const ExtractOptions &opt, const ProgressFn &progress,
                          const CancelFlag &cancel);

    static Result test(const QString &archivePath, const QString &password,
                       qint64 totalBytes, const ProgressFn &progress, const CancelFlag &cancel);

    static Result create(const CreateOptions &opt, const ProgressFn &progress,
                         const CancelFlag &cancel);

    static Result modify(const ModifyOptions &opt, const ProgressFn &progress,
                         const CancelFlag &cancel);

    // Util
    static QString normalizePath(const QString &p);
    static QString formatExtension(Format f);              // ".zip", ".tar.gz", ...
    static bool formatFromFileName(const QString &name, Format &out);
    static bool supportsPassword(Format f) { return f == Format::Zip || f == Format::Rar; }

    // Pembuatan RAR memerlukan binary rar (proprietary). Bisa tidak tersedia.
    static bool hasRarCreator();
};

} // namespace Bee
