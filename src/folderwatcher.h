// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QObject>
#include <QString>

class FolderWatchWorker;
class QThread;

// Watches one folder for changes. Starting to watch a folder opens it, which may block on a
// slow network drive; the QFileSystemWatcher therefore lives in its own thread.
class FolderWatcher : public QObject
{
    Q_OBJECT
public:
    explicit FolderWatcher(QObject *parent = nullptr);
    ~FolderWatcher() override;

    // Watches 'path' instead of the folder watched so far ("" = nothing). Returns at once.
    void watch(const QString &path);

    // Stops watching and waits (briefly) until the handle on the folder is closed: on
    // Windows the handle blocks deleting, renaming and moving the folder and its parents.
    void release();

    QString path() const { return m_path; }

Q_SIGNALS:
    void changed();

private:
    QThread *m_thread = nullptr;
    FolderWatchWorker *m_worker = nullptr; // lives in m_thread, owns the QFileSystemWatcher
    QString m_path;
};
