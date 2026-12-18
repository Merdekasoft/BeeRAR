#include "TaskRunner.h"

#include <QElapsedTimer>
#include <QtConcurrent>

#include <memory>

namespace Bee {

TaskRunner::TaskRunner(QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, [this]() {
        m_running = false;
        emit finished(m_watcher.result());
    });
}

TaskRunner::~TaskRunner()
{
    if (m_running) {
        m_cancel.store(true);
        m_watcher.waitForFinished();
    }
}

void TaskRunner::start(Job job)
{
    m_cancel.store(false);
    m_running = true;

    // Throttle: hanya teruskan progress ~25x per detik agar UI tidak kebanjiran.
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    auto lastEmit = std::make_shared<qint64>(-1000);

    ProgressFn fn = [this, timer, lastEmit](qint64 done, qint64 total, const QString &current) {
        const qint64 now = timer->elapsed();
        const bool last = (total > 0 && done >= total);
        if (!last && now - *lastEmit < 40)
            return;
        *lastEmit = now;
        emit progress(done, total, current);
    };

    m_watcher.setFuture(QtConcurrent::run([this, job = std::move(job), fn]() -> Result {
        return job(fn, m_cancel);
    }));
}

void TaskRunner::cancel()
{
    m_cancel.store(true);
}

} // namespace Bee
