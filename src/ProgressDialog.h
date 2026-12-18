#pragma once

#include "WindowChrome.h"

#include <QElapsedTimer>

class QLabel;
class QProgressBar;
class QPushButton;

namespace Bee {

class ProgressDialog : public AppDialog {
    Q_OBJECT
public:
    explicit ProgressDialog(const QString &title, QWidget *parent = nullptr);

public slots:
    void setProgress(qint64 done, qint64 total, const QString &current);

signals:
    void cancelRequested();

protected:
    void reject() override;
    void closeEvent(QCloseEvent *e) override;

private:
    void requestCancel();

    QLabel *m_current;
    QLabel *m_stats;
    QProgressBar *m_bar;
    QPushButton *m_cancel;
    QElapsedTimer m_timer;
    bool m_canceling = false;
};

} // namespace Bee
