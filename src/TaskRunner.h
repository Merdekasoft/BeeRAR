#pragma once

#include "ArchiveEngine.h"

#include <QFutureWatcher>
#include <QObject>

#include <atomic>
#include <functional>

namespace Bee {

// Menjalankan pekerjaan arsip di thread latar belakang, dengan progress (throttled) dan pembatalan.
class TaskRunner : public QObject {
    Q_OBJECT
public:
    using Job = std::function<Result(const ProgressFn &, const CancelFlag &)>;

    explicit TaskRunner(QObject *parent = nullptr);
    ~TaskRunner() override;

    void start(Job job);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progress(qint64 done, qint64 total, const QString &current);
    void finished(const Bee::Result &result);

private:
    QFutureWatcher<Result> m_watcher;
    CancelFlag m_cancel{false};
    bool m_running = false;
};

} // namespace Bee
