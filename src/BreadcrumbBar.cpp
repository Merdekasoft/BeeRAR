#include "BreadcrumbBar.h"

#include "Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>

namespace Bee {

BreadcrumbBar::BreadcrumbBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("crumbBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(8, 4, 12, 4);
    m_layout->setSpacing(0);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void BreadcrumbBar::setPath(const QString &archiveName, const QString &dir)
{
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    QStringList parts;
    if (!dir.isEmpty())
        parts = dir.split(QLatin1Char('/'), Qt::SkipEmptyParts);

    auto addButton = [&](const QString &text, const QString &target, bool last, bool first) {
        auto *b = new QToolButton(this);
        b->setObjectName(last ? QStringLiteral("crumbLast") : QStringLiteral("crumb"));
        b->setText(text);
        b->setCursor(Qt::PointingHandCursor);
        if (first) {
            b->setIcon(Theme::icon(QStringLiteral("archive"), Theme::primary));
            b->setIconSize(QSize(18, 18));
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        b->setToolTip(target.isEmpty() ? archiveName : target);
        connect(b, &QToolButton::clicked, this, [this, target]() { emit navigated(target); });
        m_layout->addWidget(b);
    };
    auto addSep = [&]() {
        auto *l = new QLabel(QStringLiteral("›"), this);
        l->setObjectName(QStringLiteral("crumbSep"));
        m_layout->addWidget(l);
    };

    addButton(archiveName, QString(), parts.isEmpty(), true);
    QString acc;
    for (int i = 0; i < parts.size(); ++i) {
        addSep();
        acc += (acc.isEmpty() ? QString() : QStringLiteral("/")) + parts[i];
        addButton(parts[i], acc, i == parts.size() - 1, false);
    }
    m_layout->addStretch(1);
}

} // namespace Bee
