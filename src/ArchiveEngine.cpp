#include "ArchiveEngine.h"

#include <archive.h>
#include <archive_entry.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <memory>
#include <vector>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Bee {

namespace {

constexpr int kBufSize = 256 * 1024;

// ---------------------------------------------------------------- util

QString errString(archive *a)
{
    const char *s = archive_error_string(a);
    return s ? QString::fromUtf8(s) : QStringLiteral("unknown error");
}

QString friendlyError(const QString &msg)
{
    const QString l = msg.toLower();
    if (l.contains(QLatin1String("unrecognized archive format")))
        return QStringLiteral("This file is not a recognized archive, or the archive is corrupt.");
    if (l.contains(QLatin1String("failed to open")) || l.contains(QLatin1String("no such file")))
        return QStringLiteral("File could not be opened: %1").arg(msg);
    if (l.contains(QLatin1String("not supported")) || l.contains(QLatin1String("unsupported")))
        return QStringLiteral("This archive feature is not supported: %1").arg(msg);
    return msg;
}

bool isPassphraseError(const QString &msg)
{
    const QString l = msg.toLower();
    return l.contains(QLatin1String("passphrase required"))
        || l.contains(QLatin1String("incorrect passphrase"))
        || l.contains(QLatin1String("password required"))
        || l.contains(QLatin1String("incorrect password"))
        || l.contains(QLatin1String("wrong password"))
        || l.contains(QLatin1String("cannot open encrypted archive"));
}

void markPassphrase(Result &r, const QString &msg)
{
    const QString l = msg.toLower();
    r.needsPassword = true;
    r.wrongPassword = l.contains(QLatin1String("incorrect"))
                   || l.contains(QLatin1String("wrong password"));
}

Result failure(const QString &msg)
{
    Result r;
    r.ok = false;
    r.error = friendlyError(msg);
    if (isPassphraseError(msg))
        markPassphrase(r, msg);
    return r;
}

// 7z menuliskan "Wrong password?" juga bila kata sandi kosong. Jangan tandai
// sebagai salah sandi bila pengguna memang belum memasukkan kata sandi.
Result externalFailure(const QString &msg, const QString &password)
{
    Result r = failure(msg);
    if (password.isEmpty())
        r.wrongPassword = false;
    return r;
}

Result canceledResult()
{
    Result r;
    r.ok = false;
    r.canceled = true;
    r.error = QStringLiteral("Canceled.");
    return r;
}

QString rarExecutable()
{
    static const QString exe = QStandardPaths::findExecutable(QStringLiteral("rar"));
    return exe;
}

int rarCompressionLevel(int level)
{
    if (level <= 0) return 0;
    if (level <= 2) return 1;
    if (level <= 4) return 2;
    if (level <= 6) return 3;
    if (level <= 8) return 4;
    return 5;
}

QString sevenZipExecutable()
{
    static const QString exe = []() {
        const char *names[] = {"7z", "7za", "7zz"};
        for (const char *name : names) {
            const QString p = QStandardPaths::findExecutable(QString::fromLatin1(name));
            if (!p.isEmpty())
                return p;
        }
        return QString();
    }();
    return exe;
}

bool isRarPath(const QString &path)
{
    const QString n = path.toLower();
    return n.endsWith(QLatin1String(".rar")) || n.endsWith(QLatin1String(".cbr"));
}

// Jalankan proses eksternal dengan pengecekan cancel. Mengembalikan exit code,
// -1 bila tidak bisa start dan -2 bila dibatalkan.
int runExternal(const QString &program, const QStringList &args, const QString &workDir,
                QString *output, const CancelFlag &cancel)
{
    if (program.isEmpty())
        return -1;
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    if (!workDir.isEmpty())
        proc.setWorkingDirectory(workDir);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start();
    if (!proc.waitForStarted(5000)) {
        if (output)
            *output = proc.errorString();
        return -1;
    }
    while (proc.state() != QProcess::NotRunning) {
        if (cancel.load()) {
            proc.kill();
            proc.waitForFinished(2000);
            return -2;
        }
        proc.waitForFinished(200);
    }
    if (output)
        *output = QString::fromLocal8Bit(proc.readAll().trimmed());
    return proc.exitCode();
}

// Ekstrak data RAR ke folder sementara memakai 7z. Dipakai karena libarchive
// tidak selalu bisa membaca data RAR5 berpassword.
int stageRarData(const QString &archive, const QString &password, QTemporaryDir &stage,
                 QString &err, const CancelFlag &cancel)
{
    if (!stage.isValid()) {
        err = QStringLiteral("Unable to create a temporary folder for RAR extraction.");
        return -1;
    }
    QStringList args;
    args << QStringLiteral("x") << QStringLiteral("-y")
         << (QStringLiteral("-o") + stage.path());
    if (!password.isEmpty())
        args << (QStringLiteral("-p") + password);
    args << archive;

    QString out;
    const int rc = runExternal(sevenZipExecutable(), args, QString(), &out, cancel);
    if (rc == -2) {
        err = QStringLiteral("Canceled.");
        return -2;
    }
    if (rc != 0)
        err = out.isEmpty() ? QStringLiteral("7z failed with exit code %1").arg(rc) : out;
    return rc;
}

QDateTime parse7zDateTime(const QString &s)
{
    if (s.size() < 19)
        return QDateTime();
    if (s.size() > 20 && s.at(19) == QLatin1Char('.'))
        return QDateTime::fromString(s.left(20) + s.mid(20, 3),
                                     QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    return QDateTime::fromString(s.left(19), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

quint32 modeFrom7zAttributes(const QString &attrs)
{
    const QString perm = attrs.trimmed().right(9);
    if (perm.size() < 9)
        return 0644;
    static const char chars[] = "rwxrwxrwx";
    static const quint32 bits[] = {0400, 0200, 0100, 0040, 0020, 0010, 0004, 0002, 0001};
    quint32 mode = 0;
    for (int i = 0; i < 9; ++i) {
        if (perm.at(i) == QLatin1Char(chars[i]))
            mode |= bits[i];
    }
    return mode;
}

// RAR dibaca memakai 7z: libarchive tidak selalu bisa membaca RAR5 berpassword,
// tidak menangani header terenkripsi, dan tidak punya dukungan multi-volume penuh.
Result listRarVia7z(const QString &archivePath, const QString &password,
                    QVector<ArchiveEntry> &entries, ArchiveInfo &info,
                    const ProgressFn &progress, const CancelFlag &cancel)
{
    const QString seven = sevenZipExecutable();
    if (seven.isEmpty())
        return failure(QStringLiteral("Reading RAR requires 7z. Install p7zip-full."));

    QStringList args;
    args << QStringLiteral("l") << QStringLiteral("-slt")
         << (QStringLiteral("-p") + password) << archivePath;
    QString out;
    const int rc = runExternal(seven, args, QString(), &out, cancel);
    if (rc == -2)
        return canceledResult();
    if (rc == -1)
        return failure(QStringLiteral("Unable to start 7z."));
    if (rc != 0)
        return externalFailure(out.isEmpty() ? QStringLiteral("7z failed with exit code %1").arg(rc)
                                             : out, password);

    const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    int sep = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).trimmed() == QLatin1String("----------")) {
            sep = i;
            break;
        }
    }
    if (sep < 0)
        return failure(QStringLiteral("Cannot parse the RAR listing."));

    for (int i = 0; i < sep; ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith(QLatin1String("Type = ")))
            info.detail = line.mid(7);
        else if (line.startsWith(QLatin1String("Physical Size = ")))
            info.archiveSize = line.mid(16).trimmed().toLongLong();
        else if (line == QLatin1String("Encrypted = +"))
            info.encrypted = true;
        else if (line.startsWith(QLatin1String("Method = ")))
            info.compression = line.mid(9);
        else if (line.startsWith(QLatin1String("Volumes = "))) {
            const QString volumes = line.mid(10).trimmed();
            if (volumes != QLatin1String("1"))
                info.detail += QStringLiteral(" (%1 volumes)").arg(volumes);
        }
    }

    info.format = info.detail.toLower().contains(QLatin1String("rar5"))
                      ? QStringLiteral("RAR5") : QStringLiteral("RAR");
    info.writable = false;
    info.writeFormat = Format::Rar;
    info.modified = QFileInfo(archivePath).lastModified();
    if (info.archiveSize <= 0)
        info.archiveSize = QFileInfo(archivePath).size();

    QHash<QString, QString> fields;
    bool haveEntry = false;
    auto flush = [&]() {
        if (!haveEntry)
            return;
        haveEntry = false;
        const QString raw = fields.value(QStringLiteral("Path"));
        if (raw.isEmpty()) {
            fields.clear();
            return;
        }
        if (fields.value(QStringLiteral("Alternate Stream")) == QLatin1String("+")) {
            fields.clear();
            return;
        }

        ArchiveEntry en;
        en.path = ArchiveEngine::normalizePath(raw);
        if (en.path.isEmpty())
            return;
        const QString attrs = fields.value(QStringLiteral("Attributes"));
        en.isDir = fields.value(QStringLiteral("Folder")) == QLatin1String("+");
        en.isSymlink = !fields.value(QStringLiteral("Symbolic Link")).isEmpty()
                    || attrs.trimmed().startsWith(QLatin1String("l"), Qt::CaseInsensitive);
        en.encrypted = fields.value(QStringLiteral("Encrypted")) == QLatin1String("+");
        en.size = fields.value(QStringLiteral("Size")).trimmed().toLongLong();
        en.modified = parse7zDateTime(fields.value(QStringLiteral("Modified")));
        en.mode = modeFrom7zAttributes(attrs);

        entries << en;
        if (en.isDir)
            ++info.dirCount;
        else
            ++info.fileCount;
        if (!en.isDir)
            info.totalSize += en.size;
        if (en.encrypted)
            info.encrypted = true;
        fields.clear();
    };

    for (int i = sep + 1; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        const int eq = line.indexOf(QLatin1String(" = "));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq);
        if (key == QLatin1String("Path") && haveEntry)
            flush();
        fields[key] = line.mid(eq + 3).trimmed();
        haveEntry = true;
    }
    flush();

    Result result;
    if (progress)
        progress(entries.size(), 0, QString());
    return result;
}

Result testRarVia7z(const QString &archivePath, const QString &password, qint64 totalBytes,
                    const ProgressFn &progress, const CancelFlag &cancel)
{
    const QString seven = sevenZipExecutable();
    if (seven.isEmpty())
        return failure(QStringLiteral("Testing RAR requires 7z. Install p7zip-full."));

    QStringList args;
    args << QStringLiteral("t") << QStringLiteral("-y")
         << (QStringLiteral("-p") + password) << archivePath;
    QString out;
    const int rc = runExternal(seven, args, QString(), &out, cancel);
    if (rc == -2)
        return canceledResult();
    if (rc == -1)
        return failure(QStringLiteral("Unable to start 7z."));
    if (rc != 0)
        return externalFailure(out.isEmpty() ? QStringLiteral("7z failed with exit code %1").arg(rc)
                                             : out, password);

    Result res;
    const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (int i = lines.size() - 1; i >= 0; --i) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith(QLatin1String("Files: "))) {
            res.processed = line.mid(7).trimmed().toInt();
            break;
        }
    }
    if (progress)
        progress(totalBytes > 0 ? totalBytes : 0, totalBytes, QString());
    return res;
}

// Membaca string dari libarchive tanpa bergantung pada locale: UTF-8 dulu, lalu wide-char,
// terakhir multibyte (locale). Nama non-ASCII tidak boleh hilang walau locale = "C".
template <typename Utf8Fn, typename WideFn, typename MbsFn>
QString readString(archive_entry *e, Utf8Fn utf8, WideFn wide, MbsFn mbs)
{
    if (const char *u = utf8(e))
        return QString::fromUtf8(u);
    if (const wchar_t *w = wide(e))
        return QString::fromWCharArray(w);
    if (const char *m = mbs(e))
        return QString::fromLocal8Bit(m);
    return QString();
}

QString entryPath(archive_entry *e)
{
    return readString(e, archive_entry_pathname_utf8, archive_entry_pathname_w, archive_entry_pathname);
}

QString entryHardlink(archive_entry *e)
{
    return readString(e, archive_entry_hardlink_utf8, archive_entry_hardlink_w, archive_entry_hardlink);
}

QString entrySymlink(archive_entry *e)
{
    return readString(e, archive_entry_symlink_utf8, archive_entry_symlink_w, archive_entry_symlink);
}

bool hasDotDot(const QString &normalized)
{
    const QStringList parts = normalized.split(QLatin1Char('/'));
    return parts.contains(QStringLiteral(".."));
}

// Apakah p termasuk dalam seleksi (p sendiri atau salah satu induknya terpilih).
bool inSet(const QString &p, const QSet<QString> &sel)
{
    if (sel.contains(p))
        return true;
    int idx = -1;
    while ((idx = p.indexOf(QLatin1Char('/'), idx + 1)) >= 0) {
        if (sel.contains(p.left(idx)))
            return true;
    }
    return false;
}

QString uniqueName(const QString &path)
{
    const QFileInfo fi(path);
    const QString dir = fi.absolutePath();
    const QString name = fi.fileName();
    QString base = name;
    QString ext;
    if (name.endsWith(QLatin1String(".tar.gz")) || name.endsWith(QLatin1String(".tar.bz2"))
        || name.endsWith(QLatin1String(".tar.xz")) || name.endsWith(QLatin1String(".tar.zst"))) {
        const int dot = name.indexOf(QLatin1String(".tar."));
        base = name.left(dot);
        ext = name.mid(dot);
    } else {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) {
            base = name.left(dot);
            ext = name.mid(dot);
        }
    }
    for (int i = 1; i < 100000; ++i) {
        const QString cand = QStringLiteral("%1/%2 (%3)%4").arg(dir, base).arg(i).arg(ext);
        if (!QFileInfo::exists(cand) && !QFileInfo(cand).isSymLink())
            return cand;
    }
    return path;
}

QString sanitizeComponent(QString part)
{
#ifdef Q_OS_WIN
    static const QString bad = QStringLiteral("<>:\"|?*");
    for (QChar &c : part) {
        if (bad.contains(c) || c.unicode() < 32)
            c = QLatin1Char('_');
    }
    while (part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' ')))
        part.chop(1);
    if (part.isEmpty())
        part = QStringLiteral("_");
#endif
    return part;
}

QString joinSafe(const QString &destBase, const QString &rel)
{
    QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (QString &p : parts)
        p = sanitizeComponent(p);
    return destBase + parts.join(QLatin1Char('/'));
}

// Pastikan induk terdekat yang sudah ada (setelah resolve symlink) masih di dalam folder tujuan.
bool parentInsideDest(const QString &path, const QString &destCanon)
{
    QString cur = QFileInfo(path).absolutePath();
    while (!QFileInfo::exists(cur) && !QFileInfo(cur).isSymLink()) {
        const int i = cur.lastIndexOf(QLatin1Char('/'));
        if (i <= 0)
            break;
        cur.truncate(i);
    }
    const QString canon = QFileInfo(cur).canonicalFilePath();
    if (canon.isEmpty())
        return false;
    const QString base = destCanon.endsWith(QLatin1Char('/')) ? destCanon : destCanon + QLatin1Char('/');
    return canon == destCanon || canon.startsWith(base) || (canon + QLatin1Char('/')) == base;
}

int openReader(archive *a, const QString &path)
{
#ifdef Q_OS_WIN
    return archive_read_open_filename_w(a, reinterpret_cast<const wchar_t *>(path.utf16()), 128 * 1024);
#else
    return archive_read_open_filename(a, QFile::encodeName(path).constData(), 128 * 1024);
#endif
}

struct ReadArchive {
    archive *a;
    explicit ReadArchive(const QString &password)
    {
        a = archive_read_new();
        archive_read_support_filter_all(a);
        archive_read_support_format_all(a);
        if (!password.isEmpty())
            archive_read_add_passphrase(a, password.toUtf8().constData());
    }
    ~ReadArchive() { archive_read_free(a); }
    ReadArchive(const ReadArchive &) = delete;
    ReadArchive &operator=(const ReadArchive &) = delete;
};

QString friendlyFormat(int code)
{
    switch (code & ARCHIVE_FORMAT_BASE_MASK) {
    case ARCHIVE_FORMAT_ZIP: return QStringLiteral("ZIP");
    case ARCHIVE_FORMAT_7ZIP: return QStringLiteral("7-Zip");
    case ARCHIVE_FORMAT_RAR: return QStringLiteral("RAR");
    case ARCHIVE_FORMAT_RAR_V5: return QStringLiteral("RAR5");
    case ARCHIVE_FORMAT_TAR: return QStringLiteral("TAR");
    case ARCHIVE_FORMAT_ISO9660: return QStringLiteral("ISO 9660");
    case ARCHIVE_FORMAT_CAB: return QStringLiteral("CAB");
    case ARCHIVE_FORMAT_LHA: return QStringLiteral("LHA/LZH");
    case ARCHIVE_FORMAT_AR: return QStringLiteral("AR");
    case ARCHIVE_FORMAT_CPIO: return QStringLiteral("CPIO");
    case ARCHIVE_FORMAT_XAR: return QStringLiteral("XAR");
    case ARCHIVE_FORMAT_WARC: return QStringLiteral("WARC");
    case ARCHIVE_FORMAT_MTREE: return QStringLiteral("MTREE");
    case ARCHIVE_FORMAT_SHAR: return QStringLiteral("SHAR");
    default: return QStringLiteral("Archive");
    }
}

QString filterName(int code)
{
    switch (code) {
    case ARCHIVE_FILTER_GZIP: return QStringLiteral("gzip");
    case ARCHIVE_FILTER_BZIP2: return QStringLiteral("bzip2");
    case ARCHIVE_FILTER_XZ: return QStringLiteral("xz");
    case ARCHIVE_FILTER_LZMA: return QStringLiteral("lzma");
    case ARCHIVE_FILTER_ZSTD: return QStringLiteral("zstd");
    case ARCHIVE_FILTER_LZ4: return QStringLiteral("lz4");
    case ARCHIVE_FILTER_LZIP: return QStringLiteral("lzip");
    case ARCHIVE_FILTER_COMPRESS: return QStringLiteral("compress");
    case ARCHIVE_FILTER_LZOP: return QStringLiteral("lzop");
    case ARCHIVE_FILTER_GRZIP: return QStringLiteral("grzip");
    case ARCHIVE_FILTER_LRZIP: return QStringLiteral("lrzip");
    default: return QString();
    }
}

#ifdef Q_OS_UNIX
QString readLinkRaw(const QString &path)
{
    const QByteArray b = QFile::encodeName(path);
    char buf[4096];
    const ssize_t n = ::readlink(b.constData(), buf, sizeof(buf));
    if (n < 0)
        return QString();
    return QFile::decodeName(QByteArray(buf, int(n)));
}
#endif

quint32 modeFromPerms(QFileDevice::Permissions p, bool isDir)
{
    quint32 m = 0;
    if (p & QFileDevice::ReadOwner) m |= 0400;
    if (p & QFileDevice::WriteOwner) m |= 0200;
    if (p & QFileDevice::ExeOwner) m |= 0100;
    if (p & QFileDevice::ReadGroup) m |= 0040;
    if (p & QFileDevice::WriteGroup) m |= 0020;
    if (p & QFileDevice::ExeGroup) m |= 0010;
    if (p & QFileDevice::ReadOther) m |= 0004;
    if (p & QFileDevice::WriteOther) m |= 0002;
    if (p & QFileDevice::ExeOther) m |= 0001;
    if (m == 0)
        m = isDir ? 0755 : 0644;
    m |= isDir ? 0700 : 0600;
    return m;
}

QFileDevice::Permissions permsFromMode(quint32 m)
{
    QFileDevice::Permissions p;
    if (m & 0400) p |= QFileDevice::ReadOwner;
    if (m & 0200) p |= QFileDevice::WriteOwner;
    if (m & 0100) p |= QFileDevice::ExeOwner;
    if (m & 0040) p |= QFileDevice::ReadGroup;
    if (m & 0020) p |= QFileDevice::WriteGroup;
    if (m & 0010) p |= QFileDevice::ExeGroup;
    if (m & 0004) p |= QFileDevice::ReadOther;
    if (m & 0002) p |= QFileDevice::WriteOther;
    if (m & 0001) p |= QFileDevice::ExeOther;
    p |= QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    return p;
}

// Ekstrak pohon berkas yang sudah dikeluarkan 7z ke folder sementara. Metadata
// berasal dari listing 7z supaya seleksi, timpa, dan izin sama seperti format lain.
Result extractStagedRar(const QString &stageRoot, const QVector<ArchiveEntry> &entries,
                        const ExtractOptions &opt, const ProgressFn &progress,
                        const CancelFlag &cancel)
{
    Result res;
    if (!QDir().mkpath(opt.destDir))
        return failure(QStringLiteral("Unable to create destination folder: %1").arg(opt.destDir));
    const QString destAbs = QDir::cleanPath(QDir(opt.destDir).absolutePath());
    const QString destCanon = QFileInfo(destAbs).canonicalFilePath();
    if (destCanon.isEmpty())
        return failure(QStringLiteral("Destination folder is inaccessible: %1").arg(opt.destDir));
    const QString destBase = destAbs.endsWith(QLatin1Char('/')) ? destAbs : destAbs + QLatin1Char('/');
    const QString stageBase = QDir(stageRoot).absolutePath() + QLatin1Char('/');

    const QSet<QString> sel(opt.selection.begin(), opt.selection.end());
    const bool all = sel.isEmpty();
    std::vector<char> buf(kBufSize);
    qint64 done = 0;

    // Folder dibuat lebih dulu karena 7z tidak menjamin induk muncul sebelum anak.
    if (opt.keepPaths) {
        for (const ArchiveEntry &en : entries) {
            if (cancel.load())
                return canceledResult();
            if (!en.isDir || !inSet(en.path, sel))
                continue;
            if (hasDotDot(en.path)) {
                res.warnings << QStringLiteral("Skipped (unsafe path): %1").arg(en.path);
                ++res.skipped;
                continue;
            }
            const QString target = joinSafe(destBase, en.path);
            if (!target.startsWith(destBase) || !parentInsideDest(target, destCanon)) {
                res.warnings << QStringLiteral("Skipped (outside destination folder): %1").arg(en.path);
                ++res.skipped;
                continue;
            }
            if (QDir().mkpath(target))
                ++res.processed;
        }
    }

    for (const ArchiveEntry &en : entries) {
        if (cancel.load())
            return canceledResult();
        if (en.isDir || (!all && !inSet(en.path, sel)))
            continue;
        if (hasDotDot(en.path)) {
            res.warnings << QStringLiteral("Skipped (unsafe path): %1").arg(en.path);
            ++res.skipped;
            done += en.size;
            continue;
        }

        const QString rel = opt.keepPaths ? en.path : en.path.section(QLatin1Char('/'), -1);
        QString target = joinSafe(destBase, rel);
        if (!target.startsWith(destBase) || !parentInsideDest(target, destCanon)) {
            res.warnings << QStringLiteral("Skipped (outside destination folder): %1").arg(en.path);
            ++res.skipped;
            done += en.size;
            continue;
        }

        const QString src = joinSafe(stageBase, en.path);
        const QFileInfo sfi(src);
        if (!sfi.exists() && !sfi.isSymLink()) {
            res.warnings << QStringLiteral("Skipped (missing in archive): %1").arg(en.path);
            ++res.skipped;
            done += en.size;
            continue;
        }
        const QDateTime srcMtime = en.modified.isNull() ? sfi.lastModified() : en.modified;

        const QFileInfo ti(target);
        if (ti.isSymLink()) {
            QFile::remove(target); // jangan menulis menembus symlink
        } else if (ti.exists()) {
            if (ti.isDir()) {
                res.warnings << QStringLiteral("Skipped (a folder with the same name already exists): %1").arg(en.path);
                ++res.skipped;
                done += en.size;
                continue;
            }
            bool proceed = true;
            switch (opt.overwrite) {
            case OverwriteMode::Overwrite: break;
            case OverwriteMode::Skip: proceed = false; break;
            case OverwriteMode::Rename: target = uniqueName(target); break;
            case OverwriteMode::UpdateNewer:
                if (!srcMtime.isNull()
                    && ti.lastModified().toSecsSinceEpoch() >= srcMtime.toSecsSinceEpoch())
                    proceed = false;
                break;
            }
            if (!proceed) {
                ++res.skipped;
                done += en.size;
                if (progress)
                    progress(done, opt.totalBytes, en.path);
                continue;
            }
        }
        QDir().mkpath(QFileInfo(target).absolutePath());

        if (sfi.isSymLink()) {
#ifdef Q_OS_UNIX
            const QString link = sfi.symLinkTarget();
            if (link.isEmpty()) {
                res.warnings << QStringLiteral("Empty symlink skipped: %1").arg(en.path);
                ++res.skipped;
            } else {
                QFile::remove(target);
                if (::symlink(QFile::encodeName(link).constData(),
                              QFile::encodeName(target).constData()) == 0)
                    ++res.processed;
                else
                    res.warnings << QStringLiteral("Failed to create symlink: %1").arg(en.path);
            }
#else
            res.warnings << QStringLiteral("Symlink skipped (not supported on this system): %1").arg(en.path);
#endif
            continue;
        }
        if (sfi.isDir()) {
            if (QDir().mkpath(target))
                ++res.processed;
            continue;
        }

        QFile in(src);
        QFile out(target);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            res.warnings << QStringLiteral("Failed to write %1: %2").arg(en.path, out.errorString());
            ++res.skipped;
            done += en.size;
            continue;
        }

        bool failed = false;
        QString failMsg;
        for (;;) {
            if (cancel.load()) {
                out.close();
                out.remove();
                return canceledResult();
            }
            const qint64 n = in.read(buf.data(), buf.size());
            if (n == 0)
                break;
            if (n < 0) {
                failed = true;
                failMsg = in.errorString();
                break;
            }
            if (out.write(buf.data(), n) != n) {
                const QString werr = out.errorString();
                out.close();
                out.remove();
                Result fr = failure(QStringLiteral("Failed to write %1: %2").arg(en.path, werr));
                fr.processed = res.processed;
                fr.warnings = res.warnings;
                return fr;
            }
            done += n;
            if (progress)
                progress(done, opt.totalBytes, en.path);
        }
        if (failed) {
            res.warnings << QStringLiteral("%1: %2").arg(en.path, failMsg);
            out.close();
            out.remove();
            ++res.skipped;
            continue;
        }

        out.setFileTime(srcMtime.isNull() ? sfi.lastModified() : srcMtime,
                        QFileDevice::FileModificationTime);
#ifdef Q_OS_UNIX
        out.setPermissions(en.mode ? permsFromMode(en.mode) : sfi.permissions());
#endif
        out.close();
        ++res.processed;
    }

    if (progress)
        progress(opt.totalBytes > 0 ? opt.totalBytes : done, opt.totalBytes, QString());
    return res;
}

// ---------------------------------------------------------------- penulisan

struct FsItem {
    enum Kind { File, Dir, Symlink };
    Kind kind = File;
    QString fsPath;
    QString arcPath;
    qint64 size = 0;
    QDateTime mtime;
    quint32 mode = 0644;
    QString linkTarget;
};

void collectInput(const QString &input, const QString &prefix, const QSet<QString> &exclude,
                  QVector<FsItem> &out, qint64 &total, QStringList &warnings)
{
    const QFileInfo fi(input);
    if (!fi.exists() && !fi.isSymLink()) {
        warnings << QStringLiteral("Not found: %1").arg(input);
        return;
    }
    const QString name = fi.fileName();
    if (name.isEmpty()) {
        warnings << QStringLiteral("Skipped (drive root): %1").arg(input);
        return;
    }

    auto makeItem = [&](const QFileInfo &f, const QString &arcPath) {
        FsItem it;
        it.fsPath = f.absoluteFilePath();
        it.arcPath = arcPath;
        it.mtime = f.lastModified();
#ifdef Q_OS_UNIX
        if (f.isSymLink()) {
            it.kind = FsItem::Symlink;
            it.linkTarget = readLinkRaw(it.fsPath);
            it.mode = 0777;
            return it;
        }
#endif
        if (f.isDir()) {
            it.kind = FsItem::Dir;
            it.mode = modeFromPerms(f.permissions(), true);
        } else {
            it.kind = FsItem::File;
            it.size = f.size();
            it.mode = modeFromPerms(f.permissions(), false);
        }
        return it;
    };

    const QString root = prefix.isEmpty() ? name : prefix + QLatin1Char('/') + name;
    FsItem rootItem = makeItem(fi, root);
    if (rootItem.kind == FsItem::File && exclude.contains(QDir::cleanPath(rootItem.fsPath)))
        return;
    total += rootItem.size;
    out.push_back(rootItem);

    if (rootItem.kind != FsItem::Dir)
        return;

    const QDir base(fi.absoluteFilePath());
    QDirIterator it(base.absolutePath(),
                    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo c = it.fileInfo();
        if (exclude.contains(QDir::cleanPath(c.absoluteFilePath())))
            continue;
        const QString rel = base.relativeFilePath(c.absoluteFilePath());
        FsItem item = makeItem(c, root + QLatin1Char('/') + rel);
        total += item.size;
        out.push_back(item);
    }
}

class Writer {
public:
    Writer() = default;
    ~Writer()
    {
        if (a)
            archive_write_free(a);
    }
    Writer(const Writer &) = delete;
    Writer &operator=(const Writer &) = delete;

    bool open(const QString &path, Format f, int level, const QString &password, QString &err)
    {
        a = archive_write_new();
        level = qBound(0, level, 9);
        auto num = [](int v) { return QByteArray::number(v); };

        switch (f) {
        case Format::Zip:
            archive_write_set_format_zip(a);
            if (level == 0) {
                archive_write_set_format_option(a, "zip", "compression", "store");
            } else {
                archive_write_set_format_option(a, "zip", "compression", "deflate");
                archive_write_set_format_option(a, "zip", "compression-level", num(level).constData());
            }
            if (!password.isEmpty()) {
                archive_write_set_format_option(a, "zip", "encryption", "aes256");
                archive_write_set_passphrase(a, password.toUtf8().constData());
            }
            break;
        case Format::SevenZip:
            archive_write_set_format_7zip(a);
            if (level == 0) {
                archive_write_set_format_option(a, "7zip", "compression", "copy");
            } else {
                archive_write_set_format_option(a, "7zip", "compression", "lzma2");
                archive_write_set_format_option(a, "7zip", "compression-level", num(level).constData());
            }
            break;
        case Format::Tar:
            archive_write_set_format_pax_restricted(a);
            break;
        case Format::TarGz:
            archive_write_set_format_pax_restricted(a);
            archive_write_add_filter_gzip(a);
            archive_write_set_filter_option(a, "gzip", "compression-level", num(level).constData());
            break;
        case Format::TarBz2:
            archive_write_set_format_pax_restricted(a);
            archive_write_add_filter_bzip2(a);
            archive_write_set_filter_option(a, "bzip2", "compression-level", num(qMax(1, level)).constData());
            break;
        case Format::TarXz:
            archive_write_set_format_pax_restricted(a);
            archive_write_add_filter_xz(a);
            archive_write_set_filter_option(a, "xz", "compression-level", num(level).constData());
            break;
        case Format::TarZst: {
            static const int zstdLevels[10] = {1, 1, 3, 3, 6, 6, 9, 12, 15, 19};
            archive_write_set_format_pax_restricted(a);
            if (archive_write_add_filter_zstd(a) < ARCHIVE_WARN) {
                err = QStringLiteral("zstd compression is not available in this libarchive build.");
                return false;
            }
            archive_write_set_filter_option(a, "zstd", "compression-level", num(zstdLevels[level]).constData());
            break;
        }
        case Format::Rar:
            err = QStringLiteral("RAR creation is handled by the external rar tool.");
            return false;
        }

#ifdef Q_OS_WIN
        const int rc = archive_write_open_filename_w(a, reinterpret_cast<const wchar_t *>(path.utf16()));
#else
        const int rc = archive_write_open_filename(a, QFile::encodeName(path).constData());
#endif
        if (rc < ARCHIVE_WARN) {
            err = QStringLiteral("Unable to create archive file: %1").arg(errString(a));
            return false;
        }
        opened = true;
        return true;
    }

    bool close(QString &err)
    {
        if (!a)
            return true;
        const int rc = archive_write_close(a);
        if (rc < ARCHIVE_WARN)
            err = errString(a);
        archive_write_free(a);
        a = nullptr;
        return rc >= ARCHIVE_WARN;
    }

    archive *a = nullptr;
    bool opened = false;
};

// Nama ditulis sebagai UTF-8. libarchive mengonversinya sesuai kebutuhan tiap format; ini
// mengandalkan locale proses berbasis UTF-8 (lihat ensureUtf8Locale di Util).
void setEntryPath(archive_entry *e, const QString &path)
{
    const QByteArray u = path.toUtf8();
    if (archive_entry_update_pathname_utf8(e, u.constData()) == 0)
        return;
    archive_entry_copy_pathname(e, QFile::encodeName(path).constData());
}

void setEntrySymlink(archive_entry *e, const QString &target)
{
    const QByteArray u = target.toUtf8();
    if (archive_entry_update_symlink_utf8(e, u.constData()) == 0)
        return;
    archive_entry_copy_symlink(e, QFile::encodeName(target).constData());
}

// Tulis satu item dari filesystem. Mengembalikan false bila error fatal (pesan di err).
bool writeFsItem(archive *a, const FsItem &it, std::vector<char> &buf, qint64 &done, qint64 total,
                 const ProgressFn &progress, const CancelFlag &cancel, QStringList &warnings,
                 QString &err, bool &canceled)
{
    QFile file;
    if (it.kind == FsItem::File) {
        file.setFileName(it.fsPath);
        if (!file.open(QIODevice::ReadOnly)) {
            warnings << QStringLiteral("Skipped (unreadable): %1").arg(it.fsPath);
            return true;
        }
    }

    archive_entry *e = archive_entry_new();
    setEntryPath(e, it.arcPath);
    archive_entry_set_perm(e, it.mode);
    archive_entry_set_mtime(e, it.mtime.isValid() ? it.mtime.toSecsSinceEpoch() : 0, 0);
    switch (it.kind) {
    case FsItem::Dir:
        archive_entry_set_filetype(e, AE_IFDIR);
        archive_entry_set_size(e, 0);
        break;
    case FsItem::Symlink:
        archive_entry_set_filetype(e, AE_IFLNK);
        setEntrySymlink(e, it.linkTarget);
        archive_entry_set_size(e, 0);
        break;
    case FsItem::File:
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_size(e, it.size);
        break;
    }

    const int rc = archive_write_header(a, e);
    archive_entry_free(e);
    if (rc < ARCHIVE_WARN) {
        err = QStringLiteral("%1: %2").arg(it.arcPath, errString(a));
        return false;
    }

    if (it.kind != FsItem::File)
        return true;

    qint64 remaining = it.size;
    while (remaining > 0) {
        if (cancel.load()) {
            canceled = true;
            return false;
        }
        const qint64 want = qMin<qint64>(remaining, qint64(buf.size()));
        qint64 n = file.read(buf.data(), want);
        if (n <= 0) {
            // berkas menyusut saat dibaca: isi sisanya dengan nol agar arsip tetap valid
            warnings << QStringLiteral("File changed while being archived: %1").arg(it.fsPath);
            std::fill(buf.begin(), buf.end(), char(0));
            n = want;
        }
        if (archive_write_data(a, buf.data(), size_t(n)) < 0) {
            err = QStringLiteral("%1: %2").arg(it.arcPath, errString(a));
            return false;
        }
        remaining -= n;
        done += n;
        if (progress)
            progress(done, total, it.arcPath);
    }
    return true;
}

bool replaceFile(const QString &tmp, const QString &target, QString &err)
{
    const QString backup = target + QStringLiteral(".beerar-bak");
    const bool hadTarget = QFileInfo::exists(target);
    if (hadTarget) {
        QFile::remove(backup);
        if (!QFile::rename(target, backup)) {
            err = QStringLiteral("Unable to overwrite old file: %1").arg(target);
            return false;
        }
    }
    if (!QFile::rename(tmp, target)) {
        if (hadTarget)
            QFile::rename(backup, target);
        err = QStringLiteral("Unable to move the result to: %1").arg(target);
        return false;
    }
    if (hadTarget)
        QFile::remove(backup);
    return true;
}

// libarchive tidak bisa menulis RAR, jadi pembuatannya didelegasikan ke binary rar.
// Berkas ditata dulu di folder sementara agar nama di dalam arsip sesuai arcPath.
Result createRarViaTool(const CreateOptions &opt, const QString &rar, const QString &tmp,
                        const QVector<FsItem> &items, qint64 total,
                        const ProgressFn &progress, const CancelFlag &cancel,
                        QStringList &warnings)
{
    QTemporaryDir stage(QDir::tempPath() + QStringLiteral("/beerar-rar-XXXXXX"));
    if (!stage.isValid())
        return failure(QStringLiteral("Unable to create a temporary folder for RAR creation."));

    Result res;
    qint64 done = 0;
    QStringList roots;
    for (const FsItem &it : items) {
        if (cancel.load())
            return canceledResult();

        const QString first = it.arcPath.section(QLatin1Char('/'), 0, 0);
        if (!first.isEmpty() && !roots.contains(first))
            roots << first;

        const QString dest = stage.filePath(it.arcPath);
        if (!QDir().mkpath(QFileInfo(dest).absolutePath())) {
            warnings << QStringLiteral("Skipped (cannot create folder): %1").arg(it.arcPath);
            continue;
        }

        bool ok = true;
        switch (it.kind) {
        case FsItem::Dir:
            ok = QDir().mkpath(dest);
            break;
        case FsItem::File:
            QFile::remove(dest);
            ok = QFile::copy(it.fsPath, dest);
            break;
        case FsItem::Symlink:
            QFile::remove(dest);
            ok = QFile::link(it.linkTarget, dest);
            break;
        }
        if (!ok) {
            warnings << QStringLiteral("Skipped (cannot stage): %1").arg(it.fsPath);
            continue;
        }
        if (it.kind == FsItem::File)
            done += it.size;
        if (progress)
            progress(done, total, it.arcPath);
        ++res.processed;
    }

    if (roots.isEmpty())
        return failure(QStringLiteral("No files can be archived."));

    QStringList args;
    args << QStringLiteral("a")
         << QStringLiteral("-r")
         << QStringLiteral("-idq")
         << QStringLiteral("-ma5")
         << QString::fromLatin1("-m%1").arg(rarCompressionLevel(opt.level));
    if (!opt.password.isEmpty())
        args << (QStringLiteral("-p") + opt.password);
    args << tmp << roots;

    QProcess proc;
    proc.setProgram(rar);
    proc.setArguments(args);
    proc.setWorkingDirectory(stage.path());
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start();
    if (!proc.waitForStarted(5000))
        return failure(QStringLiteral("Unable to start rar: %1").arg(proc.errorString()));

    while (proc.state() != QProcess::NotRunning) {
        if (cancel.load()) {
            proc.kill();
            proc.waitForFinished(2000);
            return canceledResult();
        }
        proc.waitForFinished(200);
    }

    const QByteArray output = proc.readAll().trimmed();
    if (proc.exitCode() != 0) {
        const QString msg = output.isEmpty()
                                ? QStringLiteral("rar failed with exit code %1").arg(proc.exitCode())
                                : QString::fromLocal8Bit(output);
        return failure(msg);
    }

    if (progress)
        progress(total, total, QString());
    return res;
}

} // namespace

// ---------------------------------------------------------------- util publik

QString ArchiveEngine::normalizePath(const QString &p0)
{
    QString p = p0;
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList out;
    for (const QString &part : parts) {
        if (part == QLatin1String("."))
            continue;
        out << part;
    }
    return out.join(QLatin1Char('/'));
}

QString ArchiveEngine::formatExtension(Format f)
{
    switch (f) {
    case Format::Zip: return QStringLiteral(".zip");
    case Format::SevenZip: return QStringLiteral(".7z");
    case Format::Tar: return QStringLiteral(".tar");
    case Format::TarGz: return QStringLiteral(".tar.gz");
    case Format::TarBz2: return QStringLiteral(".tar.bz2");
    case Format::TarXz: return QStringLiteral(".tar.xz");
    case Format::TarZst: return QStringLiteral(".tar.zst");
    case Format::Rar: return QStringLiteral(".rar");
    }
    return QString();
}

bool ArchiveEngine::formatFromFileName(const QString &name, Format &out)
{
    const QString n = name.toLower();
    struct Map { const char *suffix; Format f; };
    static const Map maps[] = {
        {".tar.gz", Format::TarGz}, {".tgz", Format::TarGz},
        {".tar.bz2", Format::TarBz2}, {".tbz2", Format::TarBz2}, {".tbz", Format::TarBz2},
        {".tar.xz", Format::TarXz}, {".txz", Format::TarXz},
        {".tar.zst", Format::TarZst}, {".tzst", Format::TarZst},
        {".tar", Format::Tar}, {".zip", Format::Zip}, {".7z", Format::SevenZip}, {".rar", Format::Rar},
    };
    for (const Map &m : maps) {
        if (n.endsWith(QLatin1String(m.suffix))) {
            out = m.f;
            return true;
        }
    }
    return false;
}

bool ArchiveEngine::hasRarCreator()
{
    return !rarExecutable().isEmpty();
}

// ---------------------------------------------------------------- list

Result ArchiveEngine::list(const QString &archivePath, const QString &password,
                           QVector<ArchiveEntry> &entries, ArchiveInfo &info,
                           const ProgressFn &progress, const CancelFlag &cancel)
{
    entries.clear();
    info = ArchiveInfo();

    if (isRarPath(archivePath) && !sevenZipExecutable().isEmpty())
        return listRarVia7z(archivePath, password, entries, info, progress, cancel);

    ReadArchive r(password);
    if (openReader(r.a, archivePath) != ARCHIVE_OK)
        return failure(errString(r.a));

    Result result;
    archive_entry *e = nullptr;
    int consecutiveFailures = 0;
    int unreadableNames = 0;
    for (;;) {
        if (cancel.load())
            return canceledResult();
        const int rc = archive_read_next_header(r.a, &e);
        if (rc == ARCHIVE_EOF)
            break;
        if (rc == ARCHIVE_FATAL)
            return failure(errString(r.a));
        if (rc == ARCHIVE_FAILED || rc == ARCHIVE_RETRY) {
            if (++consecutiveFailures > 100)
                return failure(errString(r.a));
            continue;
        }
        consecutiveFailures = 0;

        ArchiveEntry en;
        const QString rawPath = entryPath(e);
        if (rawPath.isEmpty())
            ++unreadableNames;
        en.path = normalizePath(rawPath);
        if (en.path.isEmpty())
            continue;
        const auto type = archive_entry_filetype(e);
        en.isDir = (type == AE_IFDIR);
        en.isSymlink = (type == AE_IFLNK);
        en.size = archive_entry_size_is_set(e) ? archive_entry_size(e) : 0;
        if (archive_entry_mtime_is_set(e))
            en.modified = QDateTime::fromSecsSinceEpoch(archive_entry_mtime(e));
        en.mode = archive_entry_perm(e);
        en.encrypted = archive_entry_is_encrypted(e) != 0;
        entries.push_back(en);

        if (en.isDir)
            ++info.dirCount;
        else
            ++info.fileCount;
        if (!en.isDir)
            info.totalSize += en.size;
        if (en.encrypted)
            info.encrypted = true;
        if (progress && (entries.size() & 0x3f) == 0)
            progress(entries.size(), 0, en.path);
    }

    const int fmt = archive_format(r.a);
    if ((fmt & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_EMPTY || fmt == 0)
        return failure(QStringLiteral("Unrecognized archive format"));

    info.format = friendlyFormat(fmt);
    info.detail = QString::fromUtf8(archive_format_name(r.a));
    QStringList filters;
    int firstFilter = ARCHIVE_FILTER_NONE;
    const int fc = archive_filter_count(r.a);
    for (int i = 0; i < fc; ++i) {
        const int code = archive_filter_code(r.a, i);
        if (code == ARCHIVE_FILTER_NONE)
            continue;
        if (firstFilter == ARCHIVE_FILTER_NONE)
            firstFilter = code;
        const QString n = filterName(code);
        filters << (n.isEmpty() ? QString::fromUtf8(archive_filter_name(r.a, i)) : n);
    }
    info.compression = filters.join(QStringLiteral(" + "));
    const QFileInfo fi(archivePath);
    info.archiveSize = fi.size();
    info.modified = fi.lastModified();

    switch (fmt & ARCHIVE_FORMAT_BASE_MASK) {
    case ARCHIVE_FORMAT_ZIP:
        info.writable = (firstFilter == ARCHIVE_FILTER_NONE);
        info.writeFormat = Format::Zip;
        break;
    case ARCHIVE_FORMAT_7ZIP:
        info.writable = (firstFilter == ARCHIVE_FILTER_NONE);
        info.writeFormat = Format::SevenZip;
        break;
    case ARCHIVE_FORMAT_TAR:
        info.writable = true;
        switch (firstFilter) {
        case ARCHIVE_FILTER_NONE: info.writeFormat = Format::Tar; break;
        case ARCHIVE_FILTER_GZIP: info.writeFormat = Format::TarGz; break;
        case ARCHIVE_FILTER_BZIP2: info.writeFormat = Format::TarBz2; break;
        case ARCHIVE_FILTER_XZ: info.writeFormat = Format::TarXz; break;
        case ARCHIVE_FILTER_ZSTD: info.writeFormat = Format::TarZst; break;
        default: info.writable = false; break;
        }
        if (filters.size() > 1)
            info.writable = false;
        break;
    case ARCHIVE_FORMAT_RAR:
    case ARCHIVE_FORMAT_RAR_V5:
        info.writeFormat = Format::Rar;
        info.writable = false;
        break;
    default:
        info.writable = false;
        break;
    }
    if (info.encrypted && info.writeFormat != Format::Zip)
        info.writable = false;
    if (unreadableNames > 0)
        result.warnings << QStringLiteral("%1 entries with unreadable names were skipped. "
                                          "Make sure the system locale uses UTF-8.").arg(unreadableNames);
    return result;
}

// ---------------------------------------------------------------- extract

Result ArchiveEngine::extract(const ExtractOptions &opt, const ProgressFn &progress,
                              const CancelFlag &cancel)
{
    if (isRarPath(opt.archivePath) && !sevenZipExecutable().isEmpty()) {
        QVector<ArchiveEntry> entries;
        ArchiveInfo info;
        const Result listed = listRarVia7z(opt.archivePath, opt.password, entries, info,
                                           progress, cancel);
        if (!listed.ok)
            return listed;

        QTemporaryDir stage(QDir::tempPath() + QStringLiteral("/beerar-rar-read-XXXXXX"));
        if (!stage.isValid())
            return failure(QStringLiteral("Unable to create a temporary folder for RAR extraction."));
        QString err;
        const int rc = stageRarData(opt.archivePath, opt.password, stage, err, cancel);
        if (rc == -2)
            return canceledResult();
        if (rc != 0)
            return externalFailure(err, opt.password);
        return extractStagedRar(stage.path(), entries, opt, progress, cancel);
    }

    Result res;
    ReadArchive r(opt.password);
    if (openReader(r.a, opt.archivePath) != ARCHIVE_OK)
        return failure(errString(r.a));

    if (!QDir().mkpath(opt.destDir))
        return failure(QStringLiteral("Unable to create destination folder: %1").arg(opt.destDir));
    const QString destAbs = QDir::cleanPath(QDir(opt.destDir).absolutePath());
    const QString destCanon = QFileInfo(destAbs).canonicalFilePath();
    if (destCanon.isEmpty())
        return failure(QStringLiteral("Destination folder is inaccessible: %1").arg(opt.destDir));
    const QString destBase = destAbs.endsWith(QLatin1Char('/')) ? destAbs : destAbs + QLatin1Char('/');

    const QSet<QString> sel(opt.selection.begin(), opt.selection.end());
    const bool all = sel.isEmpty();

    std::vector<char> buf(kBufSize);
    qint64 done = 0;
    archive_entry *e = nullptr;
    int consecutiveFailures = 0;

    for (;;) {
        if (cancel.load())
            return canceledResult();
        const int rc = archive_read_next_header(r.a, &e);
        if (rc == ARCHIVE_EOF)
            break;
        if (rc == ARCHIVE_FATAL) {
            Result f = failure(errString(r.a));
            f.processed = res.processed;
            f.warnings = res.warnings;
            return f;
        }
        if (rc == ARCHIVE_FAILED || rc == ARCHIVE_RETRY) {
            res.warnings << QStringLiteral("Entry skipped: %1").arg(errString(r.a));
            if (++consecutiveFailures > 100)
                return failure(errString(r.a));
            continue;
        }
        consecutiveFailures = 0;

        const QString p = normalizePath(entryPath(e));
        if (p.isEmpty())
            continue;
        if (!all && !inSet(p, sel))
            continue;

        const qint64 entrySize = archive_entry_size_is_set(e) ? archive_entry_size(e) : 0;
        const auto type = archive_entry_filetype(e);
        const bool isDir = (type == AE_IFDIR);

        if (hasDotDot(p)) {
            res.warnings << QStringLiteral("Skipped (unsafe path): %1").arg(p);
            ++res.skipped;
            done += entrySize;
            continue;
        }

        QString rel = p;
        if (!opt.keepPaths) {
            if (isDir)
                continue;
            rel = p.section(QLatin1Char('/'), -1);
        }
        QString target = joinSafe(destBase, rel);
        if (!target.startsWith(destBase)) {
            res.warnings << QStringLiteral("Skipped (outside destination folder): %1").arg(p);
            ++res.skipped;
            done += entrySize;
            continue;
        }

        if (isDir) {
            if (!parentInsideDest(target, destCanon)) {
                res.warnings << QStringLiteral("Skipped (outside destination folder): %1").arg(p);
                ++res.skipped;
                continue;
            }
            if (!QDir().mkpath(target))
                res.warnings << QStringLiteral("Failed to create folder: %1").arg(p);
            else
                ++res.processed;
            continue;
        }

        if (!parentInsideDest(target, destCanon)) {
            res.warnings << QStringLiteral("Skipped (outside destination folder): %1").arg(p);
            ++res.skipped;
            done += entrySize;
            continue;
        }

        // Kebijakan timpa
        const QFileInfo ti(target);
        if (ti.isSymLink()) {
            QFile::remove(target); // jangan pernah menulis menembus symlink
        } else if (ti.exists()) {
            if (ti.isDir()) {
                res.warnings << QStringLiteral("Skipped (a folder with the same name already exists): %1").arg(p);
                ++res.skipped;
                done += entrySize;
                continue;
            }
            bool proceed = true;
            switch (opt.overwrite) {
            case OverwriteMode::Overwrite: break;
            case OverwriteMode::Skip: proceed = false; break;
            case OverwriteMode::Rename: target = uniqueName(target); break;
            case OverwriteMode::UpdateNewer:
                if (archive_entry_mtime_is_set(e)
                    && ti.lastModified().toSecsSinceEpoch() >= qint64(archive_entry_mtime(e)))
                    proceed = false;
                break;
            }
            if (!proceed) {
                ++res.skipped;
                done += entrySize;
                if (progress)
                    progress(done, opt.totalBytes, p);
                continue;
            }
        }
        QDir().mkpath(QFileInfo(target).absolutePath());

        // Hard link
        const QString hl = entryHardlink(e);
        if (!hl.isEmpty()) {
            const QString src = joinSafe(destBase, normalizePath(hl));
            if (src.startsWith(destBase) && QFileInfo(src).isFile()) {
                QFile::remove(target);
                if (QFile::copy(src, target))
                    ++res.processed;
                else
                    res.warnings << QStringLiteral("Failed to copy hard link: %1").arg(p);
            } else {
                res.warnings << QStringLiteral("Hard link skipped (source missing): %1").arg(p);
            }
            continue;
        }

        if (type == AE_IFLNK) {
#ifdef Q_OS_UNIX
            const QString linkTarget = entrySymlink(e);
            if (linkTarget.isEmpty()) {
                res.warnings << QStringLiteral("Empty symlink skipped: %1").arg(p);
                continue;
            }
            QFile::remove(target);
            if (::symlink(QFile::encodeName(linkTarget).constData(), QFile::encodeName(target).constData()) == 0)
                ++res.processed;
            else
                res.warnings << QStringLiteral("Failed to create symlink: %1").arg(p);
#else
            res.warnings << QStringLiteral("Symlink skipped (not supported on this system): %1").arg(p);
#endif
            continue;
        }

        if (type != AE_IFREG && type != 0) {
            res.warnings << QStringLiteral("Special file skipped: %1").arg(p);
            continue;
        }

        QFile f(target);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            res.warnings << QStringLiteral("Failed to write %1: %2").arg(p, f.errorString());
            ++res.skipped;
            done += entrySize;
            continue;
        }

        bool failed = false;
        bool keep = false;
        QString failMsg;
        for (;;) {
            if (cancel.load()) {
                f.close();
                f.remove();
                return canceledResult();
            }
            const qint64 n = archive_read_data(r.a, buf.data(), buf.size());
            if (n == 0)
                break;
            if (n < 0) {
                failed = true;
                keep = (n == ARCHIVE_WARN); // mis. CRC tidak cocok: simpan dengan peringatan
                failMsg = errString(r.a);
                break;
            }
            if (f.write(buf.data(), n) != n) {
                const QString werr = f.errorString();
                f.close();
                f.remove();
                Result fr = failure(QStringLiteral("Failed to write %1: %2").arg(p, werr));
                fr.processed = res.processed;
                fr.warnings = res.warnings;
                return fr;
            }
            done += n;
            if (progress)
                progress(done, opt.totalBytes, p);
        }

        if (failed) {
            if (isPassphraseError(failMsg)) {
                f.close();
                f.remove();
                Result pr = failure(failMsg);
                pr.processed = res.processed;
                pr.warnings = res.warnings;
                return pr;
            }
            res.warnings << QStringLiteral("%1: %2").arg(p, failMsg);
            if (!keep) {
                f.close();
                f.remove();
                ++res.skipped;
                continue;
            }
        }

        if (archive_entry_mtime_is_set(e))
            f.setFileTime(QDateTime::fromSecsSinceEpoch(archive_entry_mtime(e)),
                          QFileDevice::FileModificationTime);
#ifdef Q_OS_UNIX
        f.setPermissions(permsFromMode(archive_entry_perm(e)));
#endif
        f.close();
        ++res.processed;
    }

    if (progress)
        progress(opt.totalBytes > 0 ? opt.totalBytes : done, opt.totalBytes, QString());
    return res;
}

// ---------------------------------------------------------------- test

Result ArchiveEngine::test(const QString &archivePath, const QString &password, qint64 totalBytes,
                           const ProgressFn &progress, const CancelFlag &cancel)
{
    if (isRarPath(archivePath) && !sevenZipExecutable().isEmpty())
        return testRarVia7z(archivePath, password, totalBytes, progress, cancel);

    Result res;
    ReadArchive r(password);
    if (openReader(r.a, archivePath) != ARCHIVE_OK)
        return failure(errString(r.a));

    std::vector<char> buf(kBufSize);
    qint64 done = 0;
    int bad = 0;
    archive_entry *e = nullptr;
    int consecutiveFailures = 0;

    for (;;) {
        if (cancel.load())
            return canceledResult();
        const int rc = archive_read_next_header(r.a, &e);
        if (rc == ARCHIVE_EOF)
            break;
        if (rc == ARCHIVE_FATAL) {
            res.ok = false;
            res.error = QStringLiteral("Corrupt archive: %1").arg(errString(r.a));
            return res;
        }
        if (rc == ARCHIVE_FAILED || rc == ARCHIVE_RETRY) {
            res.warnings << errString(r.a);
            ++bad;
            if (++consecutiveFailures > 100)
                break;
            continue;
        }
        consecutiveFailures = 0;

        const QString p = normalizePath(entryPath(e));
        if (archive_entry_filetype(e) != AE_IFREG)
            continue;

        for (;;) {
            if (cancel.load())
                return canceledResult();
            const qint64 n = archive_read_data(r.a, buf.data(), buf.size());
            if (n == 0)
                break;
            if (n < 0) {
                const QString msg = errString(r.a);
                if (isPassphraseError(msg))
                    return failure(msg);
                res.warnings << QStringLiteral("%1: %2").arg(p, msg);
                ++bad;
                break;
            }
            done += n;
            if (progress)
                progress(done, totalBytes, p);
        }
        ++res.processed;
    }

    if (bad > 0) {
        res.ok = false;
        res.error = QStringLiteral("%1 files failed the check.").arg(bad);
    }
    return res;
}

// ---------------------------------------------------------------- create

Result ArchiveEngine::create(const CreateOptions &opt, const ProgressFn &progress,
                             const CancelFlag &cancel)
{
    Result res;
    if (opt.inputs.isEmpty())
        return failure(QStringLiteral("No files selected."));

    const QString out = QFileInfo(opt.outputPath).absoluteFilePath();
    const bool rarFormat = (opt.format == Format::Rar);
    const QString tmp = out + (rarFormat ? QStringLiteral(".beerar-tmp.rar")
                                         : QStringLiteral(".beerar-tmp"));

    QSet<QString> exclude;
    exclude.insert(QDir::cleanPath(out));
    exclude.insert(QDir::cleanPath(tmp));

    QVector<FsItem> items;
    qint64 total = 0;
    for (const QString &in : opt.inputs)
        collectInput(in, QString(), exclude, items, total, res.warnings);
    if (items.isEmpty())
        return failure(QStringLiteral("No files can be archived."));

    if (rarFormat) {
        const QString rar = rarExecutable();
        if (rar.isEmpty()) {
            QFile::remove(tmp);
            return failure(QStringLiteral("RAR creation requires the 'rar' tool. "
                                          "Install rar or choose ZIP/7-Zip instead."));
        }
        Result rarRes = createRarViaTool(opt, rar, tmp, items, total, progress, cancel, res.warnings);
        rarRes.warnings = res.warnings;
        if (!rarRes.ok) {
            QFile::remove(tmp);
            return rarRes;
        }
        QString err;
        if (!replaceFile(tmp, out, err)) {
            QFile::remove(tmp);
            return failure(err);
        }
        return rarRes;
    }

    Writer w;
    QString err;
    if (!w.open(tmp, opt.format, opt.level, opt.password, err)) {
        QFile::remove(tmp);
        return failure(err);
    }

    std::vector<char> buf(kBufSize);
    qint64 done = 0;
    bool canceled = false;
    for (const FsItem &it : items) {
        if (cancel.load()) {
            canceled = true;
            break;
        }
        if (!writeFsItem(w.a, it, buf, done, total, progress, cancel, res.warnings, err, canceled))
            break;
        ++res.processed;
    }

    if (canceled || !err.isEmpty()) {
        QString ignore;
        w.close(ignore);
        QFile::remove(tmp);
        return canceled ? canceledResult() : failure(err);
    }

    if (!w.close(err)) {
        QFile::remove(tmp);
        return failure(QStringLiteral("Failed to finalize archive: %1").arg(err));
    }
    if (!replaceFile(tmp, out, err)) {
        QFile::remove(tmp);
        return failure(err);
    }
    if (progress)
        progress(total, total, QString());
    return res;
}

// ---------------------------------------------------------------- modify

Result ArchiveEngine::modify(const ModifyOptions &opt, const ProgressFn &progress,
                             const CancelFlag &cancel)
{
    Result res;
    if (opt.encrypt && opt.password.isEmpty()) {
        Result r;
        r.ok = false;
        r.needsPassword = true;
        r.error = QStringLiteral("This archive is password protected.");
        return r;
    }

    const QString out = QFileInfo(opt.archivePath).absoluteFilePath();
    const QString tmp = out + QStringLiteral(".beerar-tmp");

    QSet<QString> exclude;
    exclude.insert(QDir::cleanPath(out));
    exclude.insert(QDir::cleanPath(tmp));
    exclude.insert(QDir::cleanPath(out + QStringLiteral(".beerar-bak")));

    QVector<FsItem> items;
    qint64 addTotal = 0;
    for (const QString &in : opt.addInputs)
        collectInput(in, normalizePath(opt.prefix), exclude, items, addTotal, res.warnings);

    QSet<QString> newPaths;
    for (const FsItem &it : items)
        newPaths.insert(normalizePath(it.arcPath));
    const QSet<QString> removeSet(opt.removePaths.begin(), opt.removePaths.end());
    const qint64 total = opt.existingBytes + addTotal;

    Writer w;
    QString err;
    if (!w.open(tmp, opt.format, opt.level, opt.encrypt ? opt.password : QString(), err)) {
        QFile::remove(tmp);
        return failure(err);
    }

    std::vector<char> buf(kBufSize);
    qint64 done = 0;
    bool canceled = false;

    {
        ReadArchive r(opt.password);
        if (openReader(r.a, opt.archivePath) != ARCHIVE_OK) {
            const QString m = errString(r.a);
            QString ignore;
            w.close(ignore);
            QFile::remove(tmp);
            return failure(m);
        }

        archive_entry *e = nullptr;
        for (;;) {
            if (cancel.load()) {
                canceled = true;
                break;
            }
            const int rc = archive_read_next_header(r.a, &e);
            if (rc == ARCHIVE_EOF)
                break;
            if (rc == ARCHIVE_FATAL || rc == ARCHIVE_FAILED || rc == ARCHIVE_RETRY) {
                err = QStringLiteral("Failed to read the old archive: %1").arg(errString(r.a));
                break;
            }

            const QString p = normalizePath(entryPath(e));
            if (p.isEmpty())
                continue;
            if (!removeSet.isEmpty() && inSet(p, removeSet))
                continue;
            if (newPaths.contains(p))
                continue; // akan digantikan oleh versi baru

            const auto type = archive_entry_filetype(e);
            const bool hasData = (type == AE_IFREG) && archive_entry_size_is_set(e)
                                 && archive_entry_size(e) > 0 && entryHardlink(e).isEmpty();
            if (type == AE_IFREG && !archive_entry_size_is_set(e)) {
                err = QStringLiteral("Unknown entry size: %1").arg(p);
                break;
            }

            archive_entry *ne = archive_entry_clone(e);
            const int wr = archive_write_header(w.a, ne);
            archive_entry_free(ne);
            if (wr < ARCHIVE_WARN) {
                err = QStringLiteral("%1: %2").arg(p, errString(w.a));
                break;
            }

            if (hasData) {
                bool copyFailed = false;
                for (;;) {
                    if (cancel.load()) {
                        canceled = true;
                        break;
                    }
                    const qint64 n = archive_read_data(r.a, buf.data(), buf.size());
                    if (n == 0)
                        break;
                    if (n < 0) {
                        err = QStringLiteral("%1: %2").arg(p, errString(r.a));
                        copyFailed = true;
                        break;
                    }
                    if (archive_write_data(w.a, buf.data(), size_t(n)) < 0) {
                        err = QStringLiteral("%1: %2").arg(p, errString(w.a));
                        copyFailed = true;
                        break;
                    }
                    done += n;
                    if (progress)
                        progress(done, total, p);
                }
                if (copyFailed || canceled)
                    break;
            }
            ++res.processed;
        }
    }

    if (!canceled && err.isEmpty()) {
        for (const FsItem &it : items) {
            if (cancel.load()) {
                canceled = true;
                break;
            }
            if (!writeFsItem(w.a, it, buf, done, total, progress, cancel, res.warnings, err, canceled))
                break;
            ++res.processed;
        }
    }

    if (canceled || !err.isEmpty()) {
        QString ignore;
        w.close(ignore);
        QFile::remove(tmp);
        if (canceled)
            return canceledResult();
        Result f = failure(err);
        return f;
    }

    if (!w.close(err)) {
        QFile::remove(tmp);
        return failure(QStringLiteral("Failed to finalize archive: %1").arg(err));
    }
    if (!replaceFile(tmp, out, err)) {
        QFile::remove(tmp);
        return failure(err);
    }
    if (progress)
        progress(total, total, QString());
    return res;
}

} // namespace Bee
