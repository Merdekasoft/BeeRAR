// Uji asap GUI (platform offscreen): memuat arsip, mengambil screenshot jendela dan dialog.
#include "Dialogs.h"
#include "MainWindow.h"
#include "Theme.h"
#include "Util.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QTimer>

static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Bee::ensureUtf8Locale();
    app.setOrganizationName("BeeRAR-test");
    app.setApplicationName("BeeRAR-test");
    Bee::Theme::apply(app);
    if (argc < 3)
        return 2;
    const QString archive = argv[1];
    const QString outDir = argv[2];
    QDir().mkpath(outDir);

    Bee::MainWindow w;
    w.resize(1000, 660);
    w.show();
    wait(300);
    w.grab().save(outDir + "/1_welcome.png");

    w.openArchive(archive);
    wait(1200);
    w.grab().save(outDir + "/2_archive.png");

    Bee::CreateArchiveDialog c({archive}, QDir::homePath());
    c.show();
    wait(200);
    c.grab().save(outDir + "/3_create.png");

    Bee::ExtractDialog e(QDir::homePath(), "contoh", "Semua isi arsip: 8 berkas (3,0 MB)", true);
    e.show();
    wait(200);
    e.grab().save(outDir + "/4_extract.png");
    return 0;
}
