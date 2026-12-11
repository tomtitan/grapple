// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QCache>
#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QThreadPool>

#include <atomic>

// Loads scaled previews of image files asynchronously and caches them.
class ThumbnailProvider : public QObject
{
    Q_OBJECT
public:
    explicit ThumbnailProvider(QObject *parent = nullptr);
    ~ThumbnailProvider() override;

    static bool isImageSuffix(const QString &suffix);

    // Returns the cached thumbnail or a null pixmap. In the latter case loading is started
    // and thumbnailReady() is emitted when the image is available.
    QPixmap thumbnail(const QString &path, const QDateTime &modified, int size);

    // Drops queued (not yet running) requests, e.g. when the folder changes.
    void cancelPending();

Q_SIGNALS:
    void thumbnailReady(const QString &path);

private:
    static int bucketFor(int size);
    static QString keyFor(const QString &path, const QDateTime &modified, int bucket);
    void onLoaded(const QString &key, const QString &path, const QImage &image, int generation);

    QCache<QString, QPixmap> m_cache;
    QSet<QString> m_pending;
    QSet<QString> m_failed;
    std::atomic<int> m_generation{0};
    QThreadPool m_pool; // declared last: destroyed (and joined) first
};
