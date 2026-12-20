// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <atomic>
#include <memory>

class QTimer;

// Icons of files, folders and drives as the Windows Shell shows them. Asking the shell for an
// icon reads from the item itself, which blocks on slow network and cloud folders. The icons
// are therefore fetched in worker threads.
namespace IconLoader {

// Shell icon of 'path' in the given sizes (pixels). Blocking; call from a worker thread.
QList<QImage> loadImages(const QString &path, const QList<int> &sizes);

// Builds the icon from the result of loadImages(). GUI thread.
QIcon toIcon(const QList<QImage> &images);

} // namespace IconLoader

// Cache for the icons of a view. Unknown icons are loaded in the background; until they
// arrive, a placeholder is shown.
class IconCache : public QObject
{
    Q_OBJECT
public:
    explicit IconCache(QObject *parent = nullptr);

    // Icon for 'key' (e.g. ".txt" or "file:C:/x.exe"). 'path' is the item the shell is asked
    // for, 'size' the icon size of the view.
    QIcon icon(const QString &key, const QString &path, int size, const QIcon &placeholder);

    // Drops requests that have not been started yet, e.g. when the folder changes.
    void cancelPending();

Q_SIGNALS:
    void iconsChanged(); // at least one requested icon has arrived

private:
    static int bucketFor(int size);

    QHash<QString, QIcon> m_icons; // key|bucket -> icon
    QSet<QString> m_pending;
    QTimer *m_notifyTimer = nullptr;
    std::shared_ptr<std::atomic<int>> m_generation; // shared with the worker threads
};
