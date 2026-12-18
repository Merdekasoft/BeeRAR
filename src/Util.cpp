#include "Util.h"

#include <QLocale>

#ifndef Q_OS_WIN
#include <clocale>
#include <cstring>
#endif

namespace Bee {

QString formatSize(qint64 bytes)
{
    if (bytes < 0)
        bytes = 0;
    static const char *units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double v = double(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 5) {
        v /= 1024.0;
        ++u;
    }
    if (u == 0)
        return QStringLiteral("%1 B").arg(bytes);
    return QStringLiteral("%1 %2").arg(QLocale().toString(v, 'f', v >= 100 ? 0 : 1),
                                       QLatin1String(units[u]));
}

QString formatDuration(qint64 s)
{
    if (s < 0)
        s = 0;
    if (s >= 3600)
        return QStringLiteral("%1 h %2 m").arg(s / 3600).arg((s % 3600) / 60, 2, 10, QLatin1Char('0'));
    if (s >= 60)
        return QStringLiteral("%1 m %2 s").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1 s").arg(s);
}

bool ensureUtf8Locale()
{
#ifdef Q_OS_WIN
    return true;
#else
    auto isUtf8 = [](const char *name) {
        if (!name)
            return false;
        QByteArray n = QByteArray(name).toLower();
        return n.contains("utf-8") || n.contains("utf8");
    };
    std::setlocale(LC_CTYPE, "");
    if (isUtf8(std::setlocale(LC_CTYPE, nullptr)))
        return true;
    for (const char *candidate : {"C.UTF-8", "C.utf8", "en_US.UTF-8", "en_US.utf8"}) {
        if (std::setlocale(LC_CTYPE, candidate))
            return true;
    }
    return false;
#endif
}

} // namespace Bee
