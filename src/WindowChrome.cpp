#include "WindowChrome.h"

#include "Theme.h"

#include <QEnterEvent>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QVBoxLayout>
#include <QWindow>

#include <QtMath>

namespace Bee {

namespace {
constexpr qreal kShadowBlur = 12.0;
constexpr int kDialogShadowMargin = 12; // ruang transparan di sekitar frame dialog
constexpr qreal kDialogRadius = 10.0;
}

void RoundedShadowEffect::draw(QPainter *painter)
{
    QPoint offset;
    const QPixmap src = sourcePixmap(Qt::LogicalCoordinates, &offset);
    if (src.isNull())
        return;

    const qreal dpr = src.devicePixelRatio() > 0 ? src.devicePixelRatio() : 1.0;
    const QRectF hostRect(QPointF(0.0, 0.0), QSizeF(src.width() / dpr, src.height() / dpr));
    const QRectF frameRect(hostRect.x() + m_insets.left(), hostRect.y() + m_insets.top(),
                           hostRect.width() - m_insets.left() - m_insets.right(),
                           hostRect.height() - m_insets.top() - m_insets.bottom());
    if (!frameRect.isValid())
        return;

    QPixmap content(src.size());
    content.setDevicePixelRatio(dpr);
    content.fill(Qt::transparent);
    QPainter cp(&content);
    cp.setRenderHint(QPainter::Antialiasing, true);
    cp.drawPixmap(0, 0, src);
    cp.end();

    QImage mask(content.size(), QImage::Format_ARGB32_Premultiplied);
    mask.setDevicePixelRatio(dpr);
    mask.fill(Qt::transparent);
    QPainter mp(&mask);
    mp.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    if (m_radius > 0)
        clip.addRoundedRect(frameRect, m_radius, m_radius);
    else
        clip.addRect(frameRect);
    mp.fillPath(clip, Qt::black);
    mp.end();

    QPainter cp2(&content);
    cp2.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    cp2.drawImage(0, 0, mask);
    cp2.end();

    const qreal pad = kShadowBlur + 2.0;
    const QRectF sceneRect = hostRect.adjusted(-pad, -pad, pad, pad);
    QGraphicsScene scene;
    scene.setSceneRect(sceneRect);
    auto *item = scene.addPixmap(content);
    auto *shadow = new QGraphicsDropShadowEffect;
    shadow->setBlurRadius(kShadowBlur);
    shadow->setColor(m_shadowColor);
    shadow->setOffset(m_shadowOffset);
    item->setGraphicsEffect(shadow);

    QImage shadowImage(QSize(qCeil(sceneRect.width() * dpr), qCeil(sceneRect.height() * dpr)),
                       QImage::Format_ARGB32_Premultiplied);
    shadowImage.setDevicePixelRatio(dpr);
    shadowImage.fill(Qt::transparent);
    QPainter sp(&shadowImage);
    scene.render(&sp, QRectF(0.0, 0.0, sceneRect.width(), sceneRect.height()), sceneRect);
    sp.end();

    painter->drawPixmap(offset + sceneRect.topLeft(), QPixmap::fromImage(shadowImage));
    painter->drawPixmap(offset, content);
}

AppFrame::AppFrame(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, false);
}

void AppFrame::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Theme::surface);
}

WindowButton::WindowButton(Kind kind, QWidget *parent)
    : QAbstractButton(parent), m_kind(kind)
{
    setFixedSize(22, 22);
    setFocusPolicy(Qt::NoFocus);
}

void WindowButton::setKind(Kind kind)
{
    if (m_kind == kind)
        return;
    m_kind = kind;
    update();
}

void WindowButton::enterEvent(QEnterEvent *e)
{
    m_hover = true;
    update();
    QAbstractButton::enterEvent(e);
}

void WindowButton::leaveEvent(QEvent *e)
{
    m_hover = false;
    update();
    QAbstractButton::leaveEvent(e);
}

void WindowButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Lingkaran bergaris seperti bMusic: putih kebiruan saat idle, merah untuk tutup.
    const bool closing = m_kind == Close;
    const bool hot = m_hover || isDown();
    QColor bg, border;
    if (closing) {
        if (isDown())     { bg = QColor(0xc0, 0x39, 0x2b); border = QColor(0xa9, 0x32, 0x26); }
        else if (m_hover) { bg = QColor(0xda, 0x44, 0x53); border = QColor(0xc0, 0x39, 0x2b); }
        else              { bg = QColor(0xf7, 0xf8, 0xfa); border = QColor(0xc6, 0xcc, 0xd4); }
    } else {
        if (isDown())     { bg = QColor(0xdc, 0xe2, 0xe9); border = QColor(0x9a, 0xa4, 0xb2); }
        else if (m_hover) { bg = QColor(0xe8, 0xec, 0xf1); border = QColor(0xae, 0xb7, 0xc2); }
        else              { bg = QColor(0xf7, 0xf8, 0xfa); border = QColor(0xc6, 0xcc, 0xd4); }
    }
    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawEllipse(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));

    const bool whiteIcon = closing && hot;
    const QColor iconColor = whiteIcon ? Qt::white
                                       : (m_hover ? QColor(0x1e, 0x24, 0x2b) : QColor(0x3b, 0x40, 0x48));

    const char *themeName = nullptr;
    const char *fallbackName = "win-maximize";
    switch (m_kind) {
    case Minimize:  themeName = "window-minimize"; fallbackName = "win-minimize"; break;
    case Maximize:  themeName = "window-maximize"; fallbackName = "win-maximize"; break;
    case Restore:   themeName = "window-restore"; fallbackName = "win-restore"; break;
    case Close:     themeName = "window-close"; fallbackName = "win-close"; break;
    }

    const qreal dpr = p.device()->devicePixelRatioF();
    QPixmap icon;
    if (themeName) {
        const QIcon themed = QIcon::fromTheme(QString::fromLatin1(themeName));
        if (!themed.isNull())
            icon = themed.pixmap(QSize(10, 10), dpr, QIcon::Normal, QIcon::Off);
    }
    if (icon.isNull()) {
        // Fallback vektor lokal sudah berwarna sesuai ikonColor.
        icon = Theme::pixmap(QString::fromLatin1(fallbackName), 10, iconColor);
    } else {
        QPixmap tinted = icon;
        QPainter tp(&tinted);
        tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tp.fillRect(tinted.rect(), whiteIcon ? Qt::white : iconColor);
        icon = tinted;
    }

    QRectF target(QPointF(0.0, 0.0), QSizeF(icon.width(), icon.height()) / icon.devicePixelRatioF());
    target.moveCenter(QRectF(rect()).center());
    p.drawPixmap(target.topLeft(), icon);
}

// ============================================================== AppDialog

AppDialog::AppDialog(QWidget *parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("appDialog"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);

    // Induk transparan memberi ruang bagi bayangan; frame putih di dalamnya
    // dipotong membulat.
    m_shadowHost = new QWidget(this);
    m_shadowHost->setAttribute(Qt::WA_TranslucentBackground, true);
    m_shellLayout = new QVBoxLayout(m_shadowHost);
    m_shellLayout->setContentsMargins(kDialogShadowMargin, kDialogShadowMargin, kDialogShadowMargin,
                                      kDialogShadowMargin);
    m_shellLayout->setSpacing(0);

    m_frame = new QFrame(m_shadowHost);
    m_frame->setObjectName(QStringLiteral("appDialogFrame"));
    m_shellLayout->addWidget(m_frame);
    auto *root = new QVBoxLayout(m_frame);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- header: judul di kiri, tiga tombol jendela seperti toolbar utama
    m_header = new QFrame(m_frame);
    m_header->setObjectName(QStringLiteral("appDialogHeader"));
    m_header->setFixedHeight(44);
    m_header->installEventFilter(this);
    auto *hl = new QHBoxLayout(m_header);
    hl->setContentsMargins(16, 0, 10, 0);
    hl->setSpacing(6);
    m_titleLabel = new QLabel(m_header);
    m_titleLabel->setObjectName(QStringLiteral("appDialogTitle"));
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hl->addWidget(m_titleLabel);
    hl->addStretch(1);

    auto *controls = m_controls = new QWidget(m_header);
    auto *cl = new QHBoxLayout(controls);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(6);
    auto *minBtn = new WindowButton(WindowButton::Minimize, controls);
    m_maxBtn = new WindowButton(WindowButton::Maximize, controls);
    auto *closeBtn = new WindowButton(WindowButton::Close, controls);
    minBtn->setToolTip(tr("Minimize"));
    m_maxBtn->setToolTip(tr("Maximize"));
    closeBtn->setToolTip(tr("Close"));
    connect(minBtn, &QAbstractButton::clicked, this, &QWidget::showMinimized);
    connect(m_maxBtn, &QAbstractButton::clicked, this, [this]() {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
    });
    connect(closeBtn, &QAbstractButton::clicked, this, &QWidget::close);
    cl->addWidget(minBtn);
    cl->addWidget(m_maxBtn);
    cl->addWidget(closeBtn);
    hl->addWidget(controls);
    root->addWidget(m_header);

    // ---- isi dialog
    auto *body = new QWidget(m_frame);
    body->setObjectName(QStringLiteral("appDialogBody"));
    m_content = new QVBoxLayout(body);
    m_content->setContentsMargins(16, 14, 16, 14);
    m_content->setSpacing(10);
    root->addWidget(body, 1);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(m_shadowHost);

    m_shadow = new RoundedShadowEffect(m_shadowHost);
    m_shadow->setInsets(QMargins(kDialogShadowMargin, kDialogShadowMargin, kDialogShadowMargin,
                                 kDialogShadowMargin));
    m_shadow->setShadow(QColor(0, 0, 0, 90), QPoint(0, 3));
    m_shadow->setRadius(kDialogRadius);
    m_shadowHost->setGraphicsEffect(m_shadow);
}

QSize AppDialog::sizeHint() const
{
    if (!m_frame)
        return QDialog::sizeHint();
    const QSize inner = m_frame->sizeHint().expandedTo(m_frame->minimumSizeHint());
    return inner + QSize(2 * kDialogShadowMargin, 2 * kDialogShadowMargin);
}

bool AppDialog::event(QEvent *e)
{
    // QWidget::setWindowTitle() tidak virtual: judul header disegarkan dari event.
    if (e->type() == QEvent::WindowTitleChange && m_titleLabel)
        m_titleLabel->setText(windowTitle());
    return QDialog::event(e);
}

void AppDialog::changeEvent(QEvent *e)
{
    QDialog::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange && m_maxBtn) {
        const bool maximized = isMaximized();
        m_maxBtn->setKind(maximized ? WindowButton::Restore : WindowButton::Maximize);
        m_maxBtn->setToolTip(maximized ? tr("Restore") : tr("Maximize"));
    }
    if (e->type() != QEvent::WindowStateChange)
        return;
    // Saat maximize, bayangan dan sudut membulat dilepas agar dialog menempel
    // penuh ke tepi layar.
    const bool maximized = isMaximized();
    const int margin = maximized ? 0 : kDialogShadowMargin;
    if (m_shellLayout)
        m_shellLayout->setContentsMargins(margin, margin, margin, margin);
    if (m_shadow) {
        m_shadow->setInsets(QMargins(margin, margin, margin, margin));
        m_shadow->setRadius(maximized ? 0.0 : kDialogRadius);
    }
    if (m_controls)
        m_controls->setVisible(!maximized);
}

bool AppDialog::eventFilter(QObject *obj, QEvent *e)
{
    if (obj == m_header) {
        switch (e->type()) {
        case QEvent::MouseButtonPress: {
            auto *me = static_cast<QMouseEvent *>(e);
            if (me->button() == Qt::LeftButton && !isMaximized()) {
                if (QWindow *handle = window()->windowHandle()) {
                    handle->startSystemMove();
                }
                return true;
            }
            break;
        }
        case QEvent::MouseButtonDblClick: {
            auto *me = static_cast<QMouseEvent *>(e);
            if (me->button() == Qt::LeftButton) {
                if (isMaximized())
                    showNormal();
                else
                    showMaximized();
                return true;
            }
            break;
        }
        default:
            break;
        }
    }
    return QDialog::eventFilter(obj, e);
}

} // namespace Bee
