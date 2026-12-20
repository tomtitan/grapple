// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "folderwatcher.h"

#include <QFileSystemWatcher>
#include <QSemaphore>
#include <QThread>

#include <memory>

namespace {

void setWatchedPath(QFileSystemWatcher *watcher, const QString &path)
{
    const QStringList dirs = watcher->directories();
    if (!dirs.isEmpty())
        watcher->removePaths(dirs);
    if (!path.isEmpty())
        watcher->addPath(path);
}

} // namespace

FolderWatcher::FolderWatcher(QObject *parent)
    : QObject(parent)
{
    // No parent: the thread may outlive this object while it waits for a network drive.
    m_thread = new QThread;
    m_watcher = new QFileSystemWatcher;
    m_watcher->moveToThread(m_thread);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &FolderWatcher::changed);
    connect(m_thread, &QThread::finished, m_watcher, &QObject::deleteLater);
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
    QFileSystemWatcher *watcher = m_watcher;
    QMetaObject::invokeMethod(watcher, [watcher, path]() { setWatchedPath(watcher, path); }, Qt::QueuedConnection);
}

void FolderWatcher::release()
{
    if (m_path.isEmpty())
        return;
    m_path.clear();
    QFileSystemWatcher *watcher = m_watcher;
    const auto done = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(watcher, [watcher, done]() {
        setWatchedPath(watcher, QString());
        done->release();
    }, Qt::QueuedConnection);
    // Normally a matter of microseconds. The limit only applies while the thread is still
    // busy opening an unreachable folder.
    done->tryAcquire(1, 2000);
}
