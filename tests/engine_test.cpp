// Tes mesin arsip BeeRAR (tanpa GUI).
// Pemakaian: engine_test <folder-kerja>
#include "ArchiveEngine.h"
#include "Util.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTextStream>

#include <cstdio>

using namespace Bee;

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond, msg)                                                                         \
    do {                                                                                         \
        if (cond) {                                                                              \
            ++g_pass;                                                                            \
        } else {                                                                                 \
            ++g_fail;                                                                            \
            std::fprintf(stderr, "GAGAL  %s:%d  %s   [%s]\n", __FILE__, __LINE__, #cond,         \
                         QString(msg).toLocal8Bit().constData());                                \
        }                                                                                        \
    } while (0)

static CancelFlag g_noCancel{false};
static ProgressFn g_noProgress;

static bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(data);
    return true;
}

static int sh(const QString &cmd, QString *out = nullptr)
{
    QProcess p;
    p.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), cmd});
    p.waitForFinished(120000);
    if (out)
        *out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError());
    return p.exitCode();
}

static bool sameTree(const QString &a, const QString &b, QString *why = nullptr)
{
    QString out;
    const int rc = sh(QStringLiteral("diff -r --no-dereference '%1' '%2'").arg(a, b), &out);
    if (why)
        *why = out.left(400);
    return rc == 0;
}

static QStringList paths(const QVector<ArchiveEntry> &v)
{
    QStringList l;
    for (const auto &e : v)
        l << e.path;
    l.sort();
    return l;
}

static void makeFixture(const QString &root)
{
    QDir(root).removeRecursively();
    writeFile(root + "/readme.txt", "halo dunia\n");
    writeFile(root + "/héllo wörld.txt", "nama non-ASCII\n");
    writeFile(root + "/日本語/файл.txt", "unicode campur\n");
    writeFile(root + "/kosong.dat", "");
    writeFile(root + "/dalam/sekali/lagi/dokumen.md", "# judul\n");
    QByteArray big;
    big.reserve(3 * 1024 * 1024);
    quint32 x = 12345;
    for (int i = 0; i < 3 * 1024 * 1024; ++i) {
        x = x * 1664525u + 1013904223u;
        big.append(char((i % 7 == 0) ? (x >> 24) : (i & 0x3f)));
    }
    writeFile(root + "/besar.bin", big);
    writeFile(root + "/jalankan.sh", "#!/bin/sh\necho hi\n");
    QFile::setPermissions(root + "/jalankan.sh",
                          QFile::permissions(root + "/jalankan.sh") | QFileDevice::ExeOwner);
    sh(QStringLiteral("ln -s readme.txt '%1/tautan'").arg(root));
}

struct FormatCase {
    Format f;
    const char *name;
    int level;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Bee::ensureUtf8Locale();
    if (argc < 2) {
        std::fprintf(stderr, "pakai: engine_test <folder-kerja>\n");
        return 2;
    }
    const QString work = QDir(QString::fromLocal8Bit(argv[1])).absolutePath();
    QDir(work).removeRecursively();
    QDir().mkpath(work);
    const QString fx = work + "/fixture";
    makeFixture(fx);
    const QString src = fx; // arsipkan folder "fixture"

    // ------------------------------------------------ 1. buat -> list -> tes -> ekstrak (semua format)
    const FormatCase cases[] = {
        {Format::Zip, "zip6", 6},     {Format::Zip, "zip0", 0},       {Format::Zip, "zip9", 9},
        {Format::SevenZip, "7z6", 6}, {Format::SevenZip, "7z0", 0},   {Format::Tar, "tar", 6},
        {Format::TarGz, "tgz", 6},    {Format::TarBz2, "tbz", 6},     {Format::TarXz, "txz", 3},
        {Format::TarZst, "tzst", 6},
    };
    for (const auto &c : cases) {
        if (getenv("BEERAR_TEST_VERBOSE"))
            std::fprintf(stderr, "[format %s]\n", c.name);
        const QString out = work + "/out_" + c.name + ArchiveEngine::formatExtension(c.f);
        CreateOptions co;
        co.outputPath = out;
        co.format = c.f;
        co.level = c.level;
        co.inputs = {src};
        Result r = ArchiveEngine::create(co, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 create: %2").arg(c.name, r.error));
        CHECK(QFileInfo(out).size() > 0, c.name);
        CHECK(!QFileInfo::exists(out + ".beerar-tmp"), "tmp harus hilang");

        QVector<ArchiveEntry> ents;
        ArchiveInfo info;
        r = ArchiveEngine::list(out, QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 list: %2").arg(c.name, r.error));
        CHECK(info.fileCount == 8 || info.fileCount == 7, QString("%1 fileCount=%2").arg(c.name).arg(info.fileCount));
        CHECK(info.writable, QString("%1 writable").arg(c.name));
        CHECK(info.writeFormat == c.f, QString("%1 writeFormat").arg(c.name));
        const QStringList p = paths(ents);
        CHECK(p.contains("fixture/héllo wörld.txt"), QString("%1 nama non-ASCII: %2").arg(c.name, p.join("|")));
        CHECK(p.contains("fixture/日本語/файл.txt"), QString("%1 nama unicode").arg(c.name));
        CHECK(p.contains("fixture/dalam/sekali/lagi/dokumen.md"), c.name);

        r = ArchiveEngine::test(out, QString(), info.totalSize, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 test: %2 %3").arg(c.name, r.error, r.warnings.join(";")));

        const QString dest = work + "/ex_" + c.name;
        ExtractOptions eo;
        eo.archivePath = out;
        eo.destDir = dest;
        eo.overwrite = OverwriteMode::Overwrite;
        eo.totalBytes = info.totalSize;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 extract: %2").arg(c.name, r.error));
        QString why;
        CHECK(sameTree(fx, dest + "/fixture", &why), QString("%1 isi berbeda: %2").arg(c.name, why));
        CHECK(QFileInfo(dest + "/fixture/jalankan.sh").permissions() & QFileDevice::ExeOwner,
              QString("%1 bit eksekusi hilang").arg(c.name));
    }

    // ------------------------------------------------ 2. interoperabilitas dengan alat sistem
    {
        QString o;
        CHECK(sh(QStringLiteral("unzip -tq '%1/out_zip6.zip'").arg(work), &o) == 0, o);
        CHECK(sh(QStringLiteral("7z t '%1/out_7z6.7z'").arg(work), &o) == 0, o);
        CHECK(sh(QStringLiteral("tar -tf '%1/out_tgz.tar.gz' >/dev/null").arg(work), &o) == 0, o);
        CHECK(sh(QStringLiteral("tar -tf '%1/out_txz.tar.xz' >/dev/null").arg(work), &o) == 0, o);
        // arsip buatan alat lain harus terbaca
        sh(QStringLiteral("cd '%1' && zip -qry ext_zip.zip fixture && 7z a -snl -bso0 -bsp0 ext_7z.7z fixture "
                          "&& tar czf ext_tar.tar.gz fixture").arg(work));
        for (const char *name : {"ext_zip.zip", "ext_7z.7z", "ext_tar.tar.gz"}) {
            const QString a = work + "/" + name;
            QVector<ArchiveEntry> ents;
            ArchiveInfo info;
            Result r = ArchiveEngine::list(a, QString(), ents, info, g_noProgress, g_noCancel);
            CHECK(r.ok, QString("%1 list: %2").arg(name, r.error));
            const QString dest = work + "/exx_" + name;
            ExtractOptions eo;
            eo.archivePath = a;
            eo.destDir = dest;
            eo.overwrite = OverwriteMode::Overwrite;
            r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
            QString why;
            CHECK(r.ok && sameTree(fx, dest + "/fixture", &why), QString("%1 ekstrak: %2 %3").arg(name, r.error, why));
        }
    }

    // ------------------------------------------------ 3. ZIP berpassword
    {
        const QString out = work + "/rahasia.zip";
        CreateOptions co;
        co.outputPath = out;
        co.format = Format::Zip;
        co.password = "kata-sandi";
        co.inputs = {fx + "/readme.txt", fx + "/besar.bin"};
        Result r = ArchiveEngine::create(co, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("zip pw create: %1").arg(r.error));

        QVector<ArchiveEntry> ents;
        ArchiveInfo info;
        r = ArchiveEngine::list(out, QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(r.ok && info.encrypted, "terdeteksi terenkripsi");

        ExtractOptions eo;
        eo.archivePath = out;
        eo.destDir = work + "/ex_pw_none";
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(!r.ok && r.needsPassword && !r.wrongPassword, QString("tanpa password: ok=%1 needs=%2 err=%3").arg(r.ok).arg(r.needsPassword).arg(r.error));
        CHECK(!QFileInfo::exists(work + "/ex_pw_none/readme.txt"), "tidak boleh ada berkas sisa");

        eo.password = "salah";
        eo.destDir = work + "/ex_pw_bad";
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(!r.ok && r.needsPassword, QString("password salah: %1").arg(r.error));

        eo.password = "kata-sandi";
        eo.destDir = work + "/ex_pw_ok";
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("password benar: %1").arg(r.error));
        QString o;
        CHECK(sh(QStringLiteral("cmp '%1/readme.txt' '%2/readme.txt' && cmp '%1/besar.bin' '%2/besar.bin'").arg(fx, work + "/ex_pw_ok"), &o) == 0, o);

        // unzip sistem harus bisa membuka dengan password yang sama (AES-256 didukung 7z/unzip modern)
        CHECK(sh(QStringLiteral("7z t -pkata-sandi '%1'").arg(out), &o) == 0, o);

        r = ArchiveEngine::test(out, "kata-sandi", info.totalSize, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("test pw: %1").arg(r.error));

        // modifikasi arsip berpassword: password harus dipertahankan
        ModifyOptions mo;
        mo.archivePath = out;
        mo.format = Format::Zip;
        mo.encrypt = true;
        mo.password = "kata-sandi";
        mo.addInputs = {fx + "/kosong.dat"};
        r = ArchiveEngine::modify(mo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("modify pw: %1").arg(r.error));
        CHECK(sh(QStringLiteral("7z t -pkata-sandi '%1'").arg(out), &o) == 0, o);
        mo.password.clear();
        r = ArchiveEngine::modify(mo, g_noProgress, g_noCancel);
        CHECK(!r.ok && r.needsPassword, "modify tanpa password harus minta password");
    }

    // ------------------------------------------------ 4. tambah / ganti / hapus (modify)
    for (const FormatCase &c : {FormatCase{Format::Zip, "zip", 6}, FormatCase{Format::SevenZip, "7z", 6},
                                FormatCase{Format::TarGz, "tgz", 6}}) {
        const QString a = work + "/mod_" + c.name + ArchiveEngine::formatExtension(c.f);
        CreateOptions co;
        co.outputPath = a;
        co.format = c.f;
        co.level = 6;
        co.inputs = {fx};
        Result r = ArchiveEngine::create(co, g_noProgress, g_noCancel);
        CHECK(r.ok, r.error);

        // tambah berkas baru ke subfolder di dalam arsip + ganti readme.txt
        writeFile(work + "/baru/catatan.txt", "baru\n");
        writeFile(work + "/baru2/readme.txt", "VERSI BARU\n");
        ModifyOptions mo;
        mo.archivePath = a;
        mo.format = c.f;
        mo.addInputs = {work + "/baru/catatan.txt"};
        mo.prefix = "fixture/dalam";
        r = ArchiveEngine::modify(mo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 add: %2").arg(c.name, r.error));

        mo.addInputs = {work + "/baru2/readme.txt"};
        mo.prefix = "fixture";
        r = ArchiveEngine::modify(mo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 replace: %2").arg(c.name, r.error));

        mo.addInputs.clear();
        mo.removePaths = {"fixture/日本語", "fixture/kosong.dat"};
        r = ArchiveEngine::modify(mo, g_noProgress, g_noCancel);
        CHECK(r.ok, QString("%1 remove: %2").arg(c.name, r.error));

        QVector<ArchiveEntry> ents;
        ArchiveInfo info;
        r = ArchiveEngine::list(a, QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(r.ok, r.error);
        const QStringList p = paths(ents);
        CHECK(p.contains("fixture/dalam/catatan.txt"), QString("%1 hasil add: %2").arg(c.name, p.join("|")));
        CHECK(!p.contains("fixture/日本語") && !p.contains("fixture/日本語/файл.txt"), QString("%1 folder dihapus").arg(c.name));
        CHECK(!p.contains("fixture/kosong.dat"), c.name);
        CHECK(p.count("fixture/readme.txt") == 1, QString("%1 readme tidak boleh ganda").arg(c.name));

        const QString dest = work + "/exmod_" + c.name;
        ExtractOptions eo;
        eo.archivePath = a;
        eo.destDir = dest;
        eo.overwrite = OverwriteMode::Overwrite;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok, r.error);
        QFile f(dest + "/fixture/readme.txt");
        f.open(QIODevice::ReadOnly);
        CHECK(f.readAll() == "VERSI BARU\n", QString("%1 isi readme baru").arg(c.name));
        CHECK(QFileInfo::exists(dest + "/fixture/besar.bin"), c.name);
        QString o;
        CHECK(sh(QStringLiteral("cmp '%1/besar.bin' '%2/fixture/besar.bin'").arg(fx, dest), &o) == 0, o);
        CHECK(!QFileInfo::exists(a + ".beerar-tmp") && !QFileInfo::exists(a + ".beerar-bak"), "sisa berkas sementara");
    }

    // ------------------------------------------------ 5. keamanan: path traversal & symlink
    {
        const QString evilDir = work + "/evil";
        QDir().mkpath(evilDir);
        const QString py = QStringLiteral(R"(
import tarfile, io, os
def add(t, name, data=b'x', typ=tarfile.REGTYPE, link=None):
    ti = tarfile.TarInfo(name); ti.size = len(data) if typ == tarfile.REGTYPE else 0
    ti.type = typ
    if link: ti.linkname = link
    t.addfile(ti, io.BytesIO(data) if typ == tarfile.REGTYPE else None)
with tarfile.open(r'%1/evil.tar', 'w') as t:
    add(t, '../melarikan_diri.txt')
    add(t, '/tmp/beerar_mutlak.txt')
    add(t, 'a/../../melarikan_diri2.txt')
    add(t, 'ok.txt', b'aman')
    add(t, 'tautan', typ=tarfile.SYMTYPE, link='/tmp')
    add(t, 'tautan/lewat.txt', b'jangan')
    add(t, 'titik', typ=tarfile.SYMTYPE, link='.')
    add(t, 'naik', typ=tarfile.SYMTYPE, link='titik/..')
    add(t, 'naik/kabur.txt', b'jangan')
)").arg(evilDir);
        writeFile(work + "/mk_evil.py", py.toUtf8());
        QString o;
        CHECK(sh(QStringLiteral("python3 '%1/mk_evil.py'").arg(work), &o) == 0, o);
        QFile::remove("/tmp/beerar_mutlak.txt");
        QFile::remove("/tmp/lewat.txt");

        const QString dest = work + "/sandbox/tujuan";
        ExtractOptions eo;
        eo.archivePath = evilDir + "/evil.tar";
        eo.destDir = dest;
        eo.overwrite = OverwriteMode::Overwrite;
        Result r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok, r.error);
        CHECK(QFileInfo::exists(dest + "/ok.txt"), "berkas aman harus terekstrak");
        CHECK(!QFileInfo::exists(work + "/sandbox/melarikan_diri.txt"), "../ tidak boleh lolos");
        CHECK(!QFileInfo::exists(work + "/melarikan_diri2.txt"), "a/../../ tidak boleh lolos");
        CHECK(!QFileInfo::exists("/tmp/beerar_mutlak.txt"), "path absolut tidak boleh menulis ke luar");
        CHECK(!QFileInfo::exists("/tmp/lewat.txt"), "menulis lewat symlink keluar tidak boleh lolos");
        CHECK(!QFileInfo::exists(work + "/sandbox/kabur.txt"), "symlink berantai tidak boleh lolos");
        CHECK(!r.warnings.isEmpty(), "harus ada peringatan");
    }

    // ------------------------------------------------ 6. kebijakan timpa
    {
        const QString a = work + "/out_zip6.zip";
        const QString dest = work + "/ow";
        QDir(dest).removeRecursively();
        ExtractOptions eo;
        eo.archivePath = a;
        eo.destDir = dest;
        eo.selection = {"fixture/readme.txt"};
        eo.overwrite = OverwriteMode::Overwrite;
        Result r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok && r.processed == 1, r.error);
        writeFile(dest + "/fixture/readme.txt", "diubah pengguna");

        eo.overwrite = OverwriteMode::Skip;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok && r.skipped == 1, "skip");
        QFile f(dest + "/fixture/readme.txt");
        f.open(QIODevice::ReadOnly);
        CHECK(f.readAll() == "diubah pengguna", "skip tidak boleh menimpa");
        f.close();

        eo.overwrite = OverwriteMode::Rename;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok && QFileInfo::exists(dest + "/fixture/readme (1).txt"), "rename");

        eo.overwrite = OverwriteMode::Overwrite;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        f.open(QIODevice::ReadOnly);
        CHECK(f.readAll() == "halo dunia\n", "overwrite");
        f.close();

        // keepPaths = false
        const QString flat = work + "/flat";
        eo.destDir = flat;
        eo.selection = {"fixture/dalam"};
        eo.keepPaths = false;
        r = ArchiveEngine::extract(eo, g_noProgress, g_noCancel);
        CHECK(r.ok && QFileInfo::exists(flat + "/dokumen.md"), "tanpa struktur folder");
    }

    // ------------------------------------------------ 7. pembatalan & progress
    {
        const QString out = work + "/batal.7z";
        CancelFlag cancel{false};
        qint64 lastDone = 0, lastTotal = 0;
        ProgressFn pf = [&](qint64 d, qint64 t, const QString &) {
            lastDone = d;
            lastTotal = t;
            if (d > 500000)
                cancel.store(true);
        };
        CreateOptions co;
        co.outputPath = out;
        co.format = Format::SevenZip;
        co.inputs = {fx};
        Result r = ArchiveEngine::create(co, pf, cancel);
        CHECK(!r.ok && r.canceled, "create harus dibatalkan");
        CHECK(!QFileInfo::exists(out) && !QFileInfo::exists(out + ".beerar-tmp"), "tidak boleh ada sisa");
        CHECK(lastTotal > 3000000, QString("total progress=%1").arg(lastTotal));

        // pembatalan tidak boleh merusak arsip yang sudah ada saat modify
        const QString a = work + "/mod_zip.zip";
        const qint64 sizeBefore = QFileInfo(a).size();
        cancel.store(false);
        ModifyOptions mo;
        mo.archivePath = a;
        mo.format = Format::Zip;
        mo.addInputs = {fx + "/besar.bin"};
        mo.prefix = "tambahan";
        r = ArchiveEngine::modify(mo, pf, cancel);
        CHECK(!r.ok && r.canceled, "modify harus dibatalkan");
        CHECK(QFileInfo(a).size() == sizeBefore, "arsip asli harus utuh");
        CHECK(!QFileInfo::exists(a + ".beerar-tmp"), "tmp bersih");
    }

    // ------------------------------------------------ 8. bukan arsip & rusak
    {
        QVector<ArchiveEntry> ents;
        ArchiveInfo info;
        Result r = ArchiveEngine::list(fx + "/readme.txt", QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(!r.ok && r.error.contains("not a recognized archive", Qt::CaseInsensitive),
              QString("teks biasa: %1").arg(r.error));
        r = ArchiveEngine::list(fx + "/kosong.dat", QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(!r.ok, "berkas kosong bukan arsip");
        r = ArchiveEngine::list(work + "/tidak_ada.zip", QString(), ents, info, g_noProgress, g_noCancel);
        CHECK(!r.ok, "berkas tidak ada");

        // ZIP rusak di tengah data: tes harus gagal
        QFile::copy(work + "/out_zip0.zip", work + "/rusak.zip");
        QFile f(work + "/rusak.zip");
        f.open(QIODevice::ReadWrite);
        f.seek(2 * 1024 * 1024);
        f.write(QByteArray(64, '\xAA'));
        f.close();
        r = ArchiveEngine::test(work + "/rusak.zip", QString(), 0, g_noProgress, g_noCancel);
        CHECK(!r.ok, QString("zip rusak harus terdeteksi: %1").arg(r.error));
    }

    // ------------------------------------------------ 9. format RAR dan util
    {
        Format f;
        CHECK(ArchiveEngine::formatFromFileName("a.TAR.GZ", f) && f == Format::TarGz, "ext tar.gz");
        CHECK(ArchiveEngine::formatFromFileName("a.7z", f) && f == Format::SevenZip, "ext 7z");
        CHECK(ArchiveEngine::formatFromFileName("a.rar", f) && f == Format::Rar, "ext rar");
        CHECK(ArchiveEngine::supportsPassword(Format::Rar), "password rar");
        CHECK(ArchiveEngine::normalizePath("./a\\b//c/") == "a/b/c", "normalizePath");
    }




    std::printf("\nLULUS: %d   GAGAL: %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
