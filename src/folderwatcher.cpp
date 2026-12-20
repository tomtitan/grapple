// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "folderwatcher.h"

#include <QFileSystemWatcher>
#include <QSemaphore>
#include <QThread>

#include <memory>

// Lives in the watcher thread and owns the QFileSystemWatcher.
class FolderWatchWorker : public QObject
{
    Q_OBJECT

public:
    void setPath(const QString &path)
    {
        // The QFileSystemWatcher must be created in the thread it lives in: on Windows its
        // constructor installs a native event filter on the event dispatcher of the creating
        // thread, and its destructor removes the filter from the dispatcher of the destroying
        // thread. Created in the GUI thread and destroyed here, it would leave a dangling
        // filter behind in the GUI thread (crash after a window has been closed).
        if (!m_watcher) {
            if (path.isEmpty())
                return;
            m_watcher = new QFileSystemWatcher(this);
            connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &FolderWatchWorker::changed);
        }
        const QStringList dirs = m_watcher->directories();
        if (!dirs.isEmpty())
            m_watcher->removePaths(dirs);
        if (!path.isEmpty())
            m_watcher->addPath(path);
    }

Q_SIGNALS:
    void changed();

private:
    QFileSystemWatcher *m_watcher = nullptr;
};

FolderWatcher::FolderWatcher(QObject *parent)
    : QObject(parent)
{
    // No parent: the thread may outlive this object while it waits for a network drive.
    m_thread = new QThread;
    m_worker = new FolderWatchWorker;
    m_worker->moveToThread(m_thread);
    connect(m_worker, &FolderWatchWorker::changed, this, &FolderWatcher::changed);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    m_thread->start();
}

FolderWatcher::~FolderWatcher()
{
    m_thread->quit();
}

void FolderWatcher::watch(const QString &path)
{
    m_path = path;
    FolderWatchWorker *worker = m_worker;
    QMetaObject::invokeMethod(worker, [worker, path]() { worker->setPath(path); }, Qt::QueuedConnection);
}

void FolderWatcher::release()
{
    if (m_path.isEmpty())
        return;
    m_path.clear();
    FolderWatchWorker *worker = m_worker;
    const auto done = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(worker, [worker, done]() {
        worker->setPath(QString());
        done->release();
    }, Qt::QueuedConnection);
    // Normally a matter of microseconds. The limit only applies while the thread is still
    // busy opening an unreachable folder.
    done->tryAcquire(1, 2000);
}

#include "folderwatcher.moc"
