#include "Theme.h"

#include <QApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QStyleFactory>
#include <QSvgRenderer>

namespace Bee {
namespace Theme {

namespace {

const char *iconBody(const QString &name)
{
    static const QHash<QString, const char *> bodies = {
        {"add", "<path d='M12 5v14M5 12h14'/>"},
        {"extract", "<path d='M12 3v12M7 10l5 5 5-5M4 20h16'/>"},
        {"test", "<path d='M12 3l8 3v6c0 4.5-3.2 8-8 9-4.8-1-8-4.5-8-9V6z'/><path d='M8.5 12l2.5 2.5 4.5-5'/>"},
        {"delete", "<path d='M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3'/>"},
        {"info", "<circle cx='12' cy='12' r='9'/><path d='M12 11v6M12 7.5v.01'/>"},
        {"folder-open", "<path d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z'/>"},
        {"up", "<path d='M12 19V5M6 11l6-6 6 6'/>"},
        {"search", "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4.5 4.5'/>"},
        {"archive", "<rect x='3' y='4' width='18' height='5' rx='1'/><path d='M5 9v10a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1V9M10 13h4'/>"},
        {"close", "<path d='M6 6l12 12M18 6L6 18'/>"},
        {"menu", "<path d='M4 6h16M4 12h16M4 18h16'/>"},
        {"win-minimize", "<path d='M5 12h14'/>"},
        {"win-maximize", "<rect x='5' y='5' width='14' height='14' rx='1'/>"},
        {"win-restore", "<path d='M8 8h11v11H8z'/><path d='M5 16V5h11'/>"},
        {"win-close", "<path d='M6 6l12 12M18 6L6 18'/>"},
        {"lock", "<rect x='5' y='11' width='14' height='9' rx='2'/><path d='M8 11V8a4 4 0 0 1 8 0v3'/>"},
        {"folder-fill",
         "<path fill='#6FB1FF' stroke='none' d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z'/>"
         "<path fill='#A8D0FF' stroke='none' d='M3 10a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z'/>"},
        {"file-fill",
         "<path fill='#FFFFFF' stroke='#A8B0BC' stroke-width='1.5' d='M7 3h7l5 5v12a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z'/>"
         "<path stroke='#A8B0BC' stroke-width='1.5' d='M14 3v5h5'/>"},
        {"file-lock-fill",
         "<path fill='#FFFFFF' stroke='#A8B0BC' stroke-width='1.5' d='M7 3h7l5 5v12a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z'/>"
         "<path stroke='#A8B0BC' stroke-width='1.5' d='M14 3v5h5'/>"
         "<rect x='11' y='13' width='9' height='8' rx='1.8' fill='#3D8BFD' stroke='none'/>"
         "<path stroke='#3D8BFD' stroke-width='1.6' d='M13 13v-1.6a2.5 2.5 0 0 1 5 0V13'/>"},
    };
    const auto it = bodies.constFind(name);
    return it == bodies.constEnd() ? "" : it.value();
}

QByteArray svgFor(const QString &name, const QColor &color)
{
    if (name == QLatin1String("bee")) {
        return QByteArray(R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128">
  <rect width="128" height="128" rx="30" fill="#FFF3D6"/>
  <ellipse cx="54" cy="48" rx="13" ry="24" transform="rotate(-22 54 48)" fill="#BFE3F5"/>
  <ellipse cx="76" cy="46" rx="13" ry="24" transform="rotate(22 76 46)" fill="#BFE3F5"/>
  <ellipse cx="64" cy="80" rx="40" ry="28" fill="#FFB300"/>
  <polygon points="52,53.5 62,52.1 62,107.9 52,106.5" fill="#2B2100"/>
  <polygon points="74,52.9 84,55.8 84,104.2 74,107.1" fill="#2B2100"/>
  <polygon points="103,73 118,80 103,87" fill="#2B2100"/>
  <circle cx="40" cy="74" r="4" fill="#2B2100"/>
  <path d="M34 62q-6-10-14-12" fill="none" stroke="#2B2100" stroke-width="4" stroke-linecap="round"/>
</svg>)SVG");
    }
    QByteArray s = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='";
    s += color.name().toLatin1();
    s += "' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'>";
    s += iconBody(name);
    s += "</svg>";
    return s;
}

QString buildStyleSheet()
{
    return QStringLiteral(R"QSS(
QWidget { color: #262626; }
QMainWindow { background: transparent; }
QDialog { background: #eef0f1; }
/* Dialog tanpa bingkai (AppDialog): judul dan tombol jendela di header sendiri. */
QDialog#appDialog { background: transparent; }
QFrame#appDialogFrame { background: #eef0f1; }
QFrame#appDialogHeader {
    background: #eef0f1;
    border: none; border-bottom: 1px solid #dfe5ea;
}
QLabel#appDialogTitle {
    color: #1e242b; font-size: 10.5pt; font-weight: 600; background: transparent;
}
QWidget#appDialogBody { background: transparent; }
QWidget#central { background: #eef0f1; }

QMenuBar#globalMenu { background: transparent; border: none; padding: 0; }
QFrame#windowToolbar {
    background: #ffffff;
    border: none;
}
QFrame#windowToolbar QToolButton { padding: 6px 8px; border-radius: 3px; }
QLabel#windowTitle { font-size: 12px; font-weight: 700; color: #262626; }
QFrame#statusFrame {
    background: #eef0f1;
    border: none; border-top: 1px solid #dfe5ea;
}
QLabel#statusLabel { color: #555555; background: transparent; }

QMenuBar { background: #eef0f1; border-bottom: 1px solid #dfe5ea; padding: 1px 4px; }
QMenuBar::item { background: transparent; padding: 4px 10px; border-radius: 3px; color: #262626; }
QMenuBar::item:selected { background: #3d8bfd; color: #ffffff; }

QMenu { background: #eef0f1; border: 1px solid #dfe5ea; padding: 4px 0; }
QMenu::item { padding: 5px 30px 5px 26px; color: #262626; }
QMenu::item:selected { background: #3d8bfd; color: #ffffff; }
QMenu::item:disabled { color: #a3a3a3; background: transparent; }
QMenu::separator { height: 1px; background: #dfe5ea; margin: 4px 0; }
QMenu::indicator { left: 6px; }

QToolBar { background: #eef0f1; border: none; spacing: 4px; padding: 4px 8px; }
QToolBar::separator { width: 1px; background: #dfe5ea; margin: 6px 4px; }
QToolButton { background: transparent; border: none; border-radius: 3px; padding: 6px 10px; color: #262626; }
QToolButton:hover { background: #e2e6ea; }
QToolButton:pressed { background: #d6dae0; }
QToolButton:disabled { color: #a0a0a0; }
QToolButton::menu-indicator { image: none; }
QToolButton#crumb { padding: 5px 10px; border-radius: 4px; color: #555555; }
QToolButton#crumbLast { padding: 5px 10px; border-radius: 4px; color: #262626; font-weight: 600; }
QLabel#crumbSep { color: #8c95a1; }
QWidget#crumbBar { background: #eef0f1; border-radius: 8px; }

QLineEdit { background: #ffffff; border: 1px solid #cfcfcf; border-radius: 11px;
            padding: 4px 12px; selection-background-color: #3d8bfd; selection-color: #ffffff; }
QLineEdit:focus { border: 1px solid #8ab8f8; }
QLineEdit:disabled { color: #a0a0a0; }

QPushButton { background: #eef0f1; color: #262626; border: 1px solid #dfe5ea;
              border-radius: 6px; padding: 8px 18px; font-weight: 600; }
QPushButton:hover { background: #e2e6ea; }
QPushButton:pressed { background: #d6dae0; }
QPushButton:default { background: #3d8bfd; color: #ffffff; border-color: #2a6be0; }
QPushButton:default:hover { background: #2f7bea; }
QPushButton[primary="true"] { background: #3d8bfd; color: #ffffff; border-color: #2a6be0; }
QPushButton[primary="true"]:hover { background: #2f7bea; }
QPushButton[textButton="true"] { background: transparent; color: #2a6be0; border: none; padding: 8px 12px; }
QPushButton[textButton="true"]:hover { background: #e2e6ea; }
QPushButton:disabled { background: #e4e8ec; color: #a0a0a0; border-color: #dfe5ea; }
QPushButton:focus { outline: none; }

QTreeView { background: #ffffff; border: 1px solid #dfe5ea; border-radius: 6px; outline: 0; padding: 2px; }
QTreeView::item { height: 32px; padding-left: 6px; border-radius: 4px; }
QTreeView::item:hover { background: #e2e6ea; }
QTreeView::item:selected { background: #3d8bfd; color: #ffffff; }
QHeaderView { background: #eef0f1; border: none; }
QHeaderView::section { background: #eef0f1;
                       border: none; border-right: 1px solid #dfe5ea; border-bottom: 1px solid #dfe5ea;
                       padding: 8px 10px; color: #555555; font-weight: 600; }

QListWidget { background: #ffffff; border: 1px solid #dfe5ea; border-radius: 6px; outline: 0; }
QListWidget::item { padding: 8px 12px; border-radius: 4px; color: #262626; }
QListWidget::item:hover { background: #e2e6ea; }
QListWidget::item:selected { background: #3d8bfd; color: #ffffff; }

QScrollBar:vertical { width: 12px; background: transparent; margin: 0; }
QScrollBar::handle:vertical { background: #cdcdcd; min-height: 30px; border-radius: 4px; margin: 2px 2px; }
QScrollBar::handle:vertical:hover { background: #b8b8b8; }
QScrollBar:horizontal { height: 12px; background: transparent; margin: 0; }
QScrollBar::handle:horizontal { background: #cdcdcd; min-width: 30px; border-radius: 4px; margin: 2px 2px; }
QScrollBar::handle:horizontal:hover { background: #b8b8b8; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; background: none; border: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }

QProgressBar { background: #dfe5ea; border: none; border-radius: 4px; min-height: 8px; max-height: 8px;
               text-align: center; color: transparent; }
QProgressBar::chunk { background: #3d8bfd; border-radius: 4px; }

QComboBox { background: #ffffff; border: 1px solid #cfcfcf; border-radius: 6px; padding: 6px 10px; min-height: 20px; }
QComboBox:focus, QComboBox:on { border: 1px solid #8ab8f8; }
QComboBox::drop-down { border: none; width: 24px; }
QComboBox QAbstractItemView { background: #eef0f1; border: 1px solid #dfe5ea; border-radius: 4px;
                              selection-background-color: #3d8bfd; selection-color: #ffffff; outline: 0; padding: 4px; }

QCheckBox { spacing: 8px; padding: 4px 0; }
QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #b8b8b8; border-radius: 3px; background: #ffffff; }
QCheckBox::indicator:checked { background: #3d8bfd; border-color: #2a6be0; image: url(:/icons/check.svg); }
QCheckBox::indicator:disabled { border-color: #dedede; }

QStatusBar { background: #ffffff; color: #555555; }
QStatusBar::item { border: none; }
QToolTip { background-color: #fbfbfb; color: #262626; border: 1px solid #d3d3d3; padding: 3px 5px; }

QLabel#heroTitle { font-size: 26pt; font-weight: 700; color: #262626; }
QLabel#heroSub { font-size: 11pt; color: #6d6d6d; }
QLabel#sectionTitle { font-size: 10pt; font-weight: 700; color: #8c95a1; }
QLabel#dialogTitle { font-size: 15pt; font-weight: 600; }
QLabel#hint { color: #6d6d6d; }
QLabel#warn { color: #c62828; }
QFrame#card { background: #eef0f1; border: 1px solid #dfe5ea; border-radius: 8px; }
QFrame#dropCard { background: #eef0f1; border: 2px dashed #cfcfcf; border-radius: 10px; }

/* Sidebar kiri */
QWidget#sidebar {
    background: #eef0f1;
    border-right: 1px solid #dfe5ea;
}
QWidget#sidebar QToolButton {
    background: transparent;
    color: #262626;
    border: none;
    border-radius: 4px;
    padding: 2px;
    text-align: left;
    margin: 8px;
}
QWidget#sidebar QToolButton:hover {
    background: #e2e6ea;
    color: #1e242b;
}
QWidget#sidebar QToolButton:pressed {
    background: #d6dae0;
}

/* Area konten kanan */
QWidget#content {
    background: #ffffff;
}
)QSS");
}

} // namespace

QPixmap pixmap(const QString &name, int size, const QColor &color)
{
    QSvgRenderer renderer(svgFor(name, color));
    const qreal dpr = 2.0;
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    renderer.render(&p, QRectF(0, 0, size * dpr, size * dpr));
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QIcon icon(const QString &name, const QColor &color)
{
    static QHash<QString, QIcon> cache;
    const QString key = name + QLatin1Char('|') + color.name();
    const auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return it.value();

    QIcon ic;
    const int sizes[] = {16, 20, 24, 32, 48, 64, 128};
    QColor disabled = color;
    disabled.setAlphaF(0.38);
    for (int s : sizes) {
        ic.addPixmap(pixmap(name, s, color), QIcon::Normal);
        ic.addPixmap(pixmap(name, s, disabled), QIcon::Disabled);
    }
    cache.insert(key, ic);
    return ic;
}

QIcon actionIcon(const QString &name)
{
    static const QHash<QString, const char *> breezeNames = {
        {QStringLiteral("folder-open"), "document-open"},
        {QStringLiteral("folder-add"), "folder-add"},
        {QStringLiteral("archive"), "document-new"},
        {QStringLiteral("add"), "archive-insert"},
        {QStringLiteral("extract"), "archive-extract"},
        {QStringLiteral("test"), "emblem-checked"},
        {QStringLiteral("delete"), "edit-delete"},
        {QStringLiteral("info"), "help-about"},
        {QStringLiteral("up"), "go-up"},
        {QStringLiteral("close"), "window-close"},
        {QStringLiteral("quit"), "application-exit"},
        {QStringLiteral("search"), "edit-find"},
        {QStringLiteral("menu"), "application-menu"},
    };
    const auto it = breezeNames.constFind(name);
    if (it != breezeNames.constEnd()) {
        const QIcon themed = QIcon::fromTheme(QString::fromLatin1(it.value()));
        if (!themed.isNull())
            return themed;
    }
    return icon(name);
}

void apply(QApplication &app)
{
    QIcon::setThemeName(QStringLiteral("breeze"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette pal;
    const QColor text(0x26, 0x26, 0x26);
    pal.setColor(QPalette::Window, QColor(0xee, 0xf0, 0xf1));
    pal.setColor(QPalette::WindowText, text);
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::AlternateBase, QColor(0xf4, 0xf5, 0xf8));
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::Button, QColor(0xee, 0xf0, 0xf1));
    pal.setColor(QPalette::ButtonText, text);
    pal.setColor(QPalette::ToolTipBase, QColor(0xfb, 0xfb, 0xfb));
    pal.setColor(QPalette::ToolTipText, text);
    pal.setColor(QPalette::PlaceholderText, QColor(0x9b, 0x9b, 0x9b));
    pal.setColor(QPalette::Highlight, primary);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::Link, primary);
    pal.setColor(QPalette::Inactive, QPalette::Highlight, QColor(0xd3, 0xd3, 0xd3));
    pal.setColor(QPalette::Inactive, QPalette::HighlightedText, QColor(0x20, 0x20, 0x20));
    const QColor dim(0xa0, 0xa0, 0xa0);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, dim);
    pal.setColor(QPalette::Disabled, QPalette::Text, dim);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, dim);
    app.setPalette(pal);

    QFont font;
    font.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Helvetica Neue"),
                      QStringLiteral("Noto Sans"), QStringLiteral("Cantarell"),
                      QStringLiteral("DejaVu Sans")});
    font.setPixelSize(12);
    app.setFont(font);

    app.setStyleSheet(buildStyleSheet());
}

} // namespace Theme
} // namespace Bee
