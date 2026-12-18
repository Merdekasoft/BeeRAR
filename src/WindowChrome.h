#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QDialog>
#include <QGraphicsEffect>
#include <QMargins>
#include <QPoint>
#include <QWidget>

class QPainter;
class QFrame;
class QLabel;
class QVBoxLayout;

namespace Bee {

// Satu efek untuk sudut membulat antialiased dan bayangan lembut. Mask QRegion
// bersifat 1-bit sehingga tepinya bergerigi; dua QGraphicsEffect tidak bisa
// ditumpuk, jadi keduanya digabung di sini.
class RoundedShadowEffect : public QGraphicsEffect {
public:
    explicit RoundedShadowEffect(QWidget *parent = nullptr) : QGraphicsEffect(parent) {}

    void setRadius(qreal radius) { m_radius = radius; update(); }
    void setInsets(const QMargins &insets) { m_insets = insets; update(); }
    void setShadow(const QColor &color, const QPoint &offset)
    {
        m_shadowColor = color;
        m_shadowOffset = offset;
        update();
    }

protected:
    void draw(QPainter *painter) override;

private:
    qreal m_radius = 10.0;
    QMargins m_insets;
    QColor m_shadowColor{0, 0, 0, 90};
    QPoint m_shadowOffset{0, 3};
};

// Frame utama jendela tanpa dekorasi native: sudut melengkung, tanpa border.
class AppFrame : public QWidget {
public:
    explicit AppFrame(QWidget *parent = nullptr);
    void setRounded(bool on) { m_rounded = on; update(); }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    bool m_rounded = true;
};

// Tombol jendela yang menyatu di toolbar (bukan title bar terpisah).
class WindowButton : public QAbstractButton {
    Q_OBJECT
public:
    enum Kind { Minimize, Maximize, Restore, Close };

    explicit WindowButton(Kind kind, QWidget *parent = nullptr);
    void setKind(Kind kind);

protected:
    void paintEvent(QPaintEvent *e) override;
    void enterEvent(QEnterEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    Kind m_kind;
    bool m_hover = false;
};

// Dialog tanpa bingkai native dengan header seragam (judul + tombol jendela),
// gaya AppDialog bMusic. Isi ditambahkan ke contentLayout(); judul dari windowTitle().
class AppDialog : public QDialog {
    Q_OBJECT
public:
    explicit AppDialog(QWidget *parent = nullptr);
    QVBoxLayout *contentLayout() const { return m_content; }
    // Ukuran dihitung dari frame (header + isi), bukan dari layout host transparan
    // yang anak-anaknya belum tampil saat ukuran pertama kali diminta.
    QSize sizeHint() const override;

protected:
    bool event(QEvent *e) override;
    bool eventFilter(QObject *obj, QEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    QWidget *m_shadowHost = nullptr;
    QFrame *m_frame = nullptr;
    QFrame *m_header = nullptr;
    QLabel *m_titleLabel = nullptr;
    QVBoxLayout *m_shellLayout = nullptr;
    QVBoxLayout *m_content = nullptr;
    RoundedShadowEffect *m_shadow = nullptr;
    WindowButton *m_maxBtn = nullptr;
    QWidget *m_controls = nullptr;
};

} // namespace Bee
