#pragma once

#include <QWidget>

class QHBoxLayout;

namespace Bee {

// Bilah jalur gaya Material: [ikon arsip] nama-arsip › folder › subfolder
class BreadcrumbBar : public QWidget {
    Q_OBJECT
public:
    explicit BreadcrumbBar(QWidget *parent = nullptr);

    void setPath(const QString &archiveName, const QString &dir);

signals:
    void navigated(const QString &dir);

private:
    QHBoxLayout *m_layout;
};

} // namespace Bee
