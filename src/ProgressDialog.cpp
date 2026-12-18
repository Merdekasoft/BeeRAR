#include "ProgressDialog.h"

#include "Util.h"

#include <QCloseEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace Bee {

ProgressDialog::ProgressDialog(const QString &title, QWidget *parent)
    : AppDialog(parent)
{
    setWindowTitle(title);
    setModal(true);
    setMinimumWidth(460);

    m_current = new QLabel(QStringLiteral("Preparing…"), this);
    m_current->setObjectName(QStringLiteral("hint"));
    m_current->setTextInteractionFlags(Qt::NoTextInteraction);
    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 0);
    m_bar->setTextVisible(false);
    m_stats = new QLabel(this);
    m_stats->setObjectName(QStringLiteral("hint"));
    m_cancel = new QPushButton(QStringLiteral("Cancel"), this);
    m_cancel->setProperty("textButton", true);
    m_cancel->setAutoDefault(false);
    connect(m_cancel, &QPushButton::clicked, this, &ProgressDialog::requestCancel);

    auto *btnRow = new QHBoxLayout;
    btnRow->addWidget(m_stats, 1);
    btnRow->addWidget(m_cancel);

    auto *lay = contentLayout();
    lay->setSpacing(14);
    lay->addWidget(m_current);
    lay->addWidget(m_bar);
    lay->addLayout(btnRow);

    m_timer.start();
}

void ProgressDialog::setProgress(qint64 done, qint64 total, const QString &current)
{
    if (m_canceling)
        return;
    if (!current.isEmpty()) {
        const QFontMetrics fm(m_current->font());
        m_current->setText(fm.elidedText(current, Qt::ElideMiddle, 400));
    }
    if (total > 0) {
        if (m_bar->maximum() == 0)
            m_bar->setRange(0, 1000);
        m_bar->setValue(int(qBound(qint64(0), qint64(done * 1000 / total), qint64(1000))));
        const qint64 ms = qMax<qint64>(1, m_timer.elapsed());
        const double speed = double(done) * 1000.0 / double(ms);
        QString s = QStringLiteral("%1 of %2").arg(formatSize(done), formatSize(total));
        if (ms > 800 && speed > 1.0) {
            s += QStringLiteral("  •  %1/s").arg(formatSize(qint64(speed)));
            const qint64 remain = qint64(double(total - done) / speed);
            s += QStringLiteral("  •  %1 remaining").arg(formatDuration(remain));
        }
        m_stats->setText(s);
    } else {
        m_bar->setRange(0, 0);
        if (done > 0)
            m_stats->setText(QStringLiteral("%1 entries read").arg(done));
    }
}

void ProgressDialog::requestCancel()
{
    if (m_canceling)
        return;
    m_canceling = true;
    m_cancel->setEnabled(false);
    m_current->setText(QStringLiteral("Canceling…"));
    m_bar->setRange(0, 0);
    emit cancelRequested();
}

void ProgressDialog::reject()
{
    requestCancel();
}

void ProgressDialog::closeEvent(QCloseEvent *e)
{
    // Tutup lewat X/Esc dianggap pembatalan; dialog ditutup oleh pemanggil saat tugas selesai.
    if (isVisible() && !m_canceling) {
        requestCancel();
        e->ignore();
        return;
    }
    e->accept();
}

} // namespace Bee
