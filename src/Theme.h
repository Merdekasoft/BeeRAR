#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QApplication;

namespace Bee {
namespace Theme {

// Palet terang ala iTunes 12 (sama seperti bMusic): abu-abu muda, aksen biru.
inline const QColor primary("#3D8BFD");
inline const QColor onPrimary("#FFFFFF");
inline const QColor primaryContainer("#D9E8FF");
inline const QColor onPrimaryContainer("#102A4C");
inline const QColor secondaryContainer("#EEF0F1");
inline const QColor onSecondaryContainer("#262626");
inline const QColor surface("#EEF0F1");
inline const QColor surfaceLow("#EEF0F1");
inline const QColor surfaceContainer("#EEF0F1");
inline const QColor surfaceHigh("#E4E4E4");
inline const QColor surfaceHighest("#DCDCDC");
inline const QColor onSurface("#262626");
inline const QColor onSurfaceVariant("#555555");
inline const QColor outline("#B8B8B8");
inline const QColor outlineVariant("#D2D2D2");
inline const QColor error("#C62828");
inline const QColor honey("#F5B000"); // kompatibilitas lama; tidak dipakai lagi.

void apply(QApplication &app);

// Ikon aksi memakai tema Breeze (sama seperti bMusic), dengan fallback vektor lokal.
QIcon actionIcon(const QString &name);

// Ikon vektor (24x24, garis) diwarnai sesuai kebutuhan. Nama: add, extract, test, delete, info,
// folder-open, up, search, archive, close, lock, folder-fill, file-fill, file-lock-fill, bee,
// menu, win-minimize, win-maximize, win-restore, win-close.
QIcon icon(const QString &name, const QColor &color = onSurfaceVariant);

QPixmap pixmap(const QString &name, int size, const QColor &color = onSurfaceVariant);

} // namespace Theme
} // namespace Bee
