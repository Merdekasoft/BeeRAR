#include "MainWindow.h"
#include "Theme.h"
#include "Util.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("BeeRAR"));
    QApplication::setOrganizationName(QStringLiteral("BeeRAR"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QApplication::setApplicationDisplayName(QStringLiteral("BeeRAR"));
    QGuiApplication::setDesktopFileName(QStringLiteral("beerar"));

    // libarchive mengonversi nama berkas lewat locale: pastikan locale berbasis UTF-8.
    Bee::ensureUtf8Locale();

    Bee::Theme::apply(app);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("BeeRAR — archive manager"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption extractHere({QStringLiteral("x"), QStringLiteral("extract-here")},
                                   QStringLiteral("Extract archives into the same folder, then exit."));
    QCommandLineOption extractFolder({QStringLiteral("X"), QStringLiteral("extract-to-folder")},
                                     QStringLiteral("Extract archives into a subfolder named after each archive, then exit."));
    QCommandLineOption addOpt({QStringLiteral("a"), QStringLiteral("add")},
                              QStringLiteral("Create a new archive from the given files/folders."));
    parser.addOption(extractHere);
    parser.addOption(extractFolder);
    parser.addOption(addOpt);
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("Archive to open, or files to archive (--add)."),
                                 QStringLiteral("[files...]"));
    parser.process(app);

    const QStringList args = parser.positionalArguments();

    Bee::MainWindow w;

    if (parser.isSet(extractHere) || parser.isSet(extractFolder)) {
        app.setQuitOnLastWindowClosed(false);
        QTimer::singleShot(0, &w, [&]() { w.extractCommand(args, parser.isSet(extractFolder)); });
        return app.exec();
    }

    w.show();
    if (parser.isSet(addOpt)) {
        QTimer::singleShot(0, &w, [&]() { w.createArchiveFrom(args); });
    } else if (!args.isEmpty()) {
        const QString path = args.first();
        QTimer::singleShot(0, &w, [&w, path]() { w.openArchive(path); });
    }
    return app.exec();
}
