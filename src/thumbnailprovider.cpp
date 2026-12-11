// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "thumbnailprovider.h"

#include <QImageReader>
#include <QRunnable>

ThumbnailProvider::ThumbnailProvider(QObject *parent)
    : QObject(parent)
{
    m_cache.setMaxCost(256 * 1024 * 1024); // cost = bytes of the pixmaps
    m_pool.setMaxThreadCount(qMax(2, QThread::idealThreadCount() / 2));
}

ThumbnailProvider::~ThumbnailProvider()
{
    m_pool.clear();
    m_pool.waitForDone();
}

bool ThumbnailProvider::isImageSuffix(const QString &suffix)
{
    static const QSet<QString> formats = [] {
        QSet<QString> s;
        const auto list = QImageReader::supportedImageFormats();
        for (const QByteArray &f : list)
            s.insert(QString::fromLatin1(f).toLower());
        s.insert(QStringLiteral("jpeg"));
        s.remove(QStringLiteral("pdf"));
        return s;
    }();
    return !suffix.isEmpty() && formats.contains(suffix);
}

int ThumbnailProvider::bucketFor(int size)
{
    if (size <= 64)
        return 64;
    if (size <= 128)
        return 128;
    return 256;
}

QString ThumbnailProvider::keyFor(const QString &path, const QDateTime &modified, int bucket)
{
    return path + QLatin1Char('|') + QString::number(modified.toMSecsSinceEpoch()) + QLatin1Char('|')
        + QString::number(bucket);
}

QPixmap ThumbnailProvider::thumbnail(const QString &path, const QDateTime &modified, int size)
{
    const int bucket = bucketFor(size);
    const QString key = keyFor(path, modified, bucket);
    if (QPixmap *pm = m_cache.object(key))
        return *pm;
    if (m_failed.contains(key) || m_pending.contains(key))
        return QPixmap();

    m_pending.insert(key);
    const int generation = m_generation.load();
    QRunnable *job = QRunnable::create([this, key, path, bucket, generation]() {
        if (generation != m_generation.load())
            return;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QSize sz = reader.size();
        if (sz.isValid() && (sz.width() > bucket || sz.height() > bucket)) {
            sz.scale(bucket, bucket, Qt::KeepAspectRatio);
            reader.setScaledSize(sz.expandedTo(QSize(1, 1)));
        }
        QImage image = reader.read();
        if (!image.isNull() && (image.width() > bucket || image.height() > bucket))
            image = image.scaled(bucket, bucket, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QMetaObject::invokeMethod(this, [this, key, path, image, generation]() {
            onLoaded(key, path, image, generation);
        }, Qt::QueuedConnection);
    });
    m_pool.start(job);
    return QPixmap();
}

void ThumbnailProvider::cancelPending()
{
    ++m_generation;
    m_pool.clear();
    m_pending.clear();
}

void ThumbnailProvider::onLoaded(const QString &key, const QString &path, const QImage &image, int generation)
{
    m_pending.remove(key);
    if (generation != m_generation.load())
        return;
    if (image.isNull()) {
        m_failed.insert(key);
        return;
    }
    auto *pm = new QPixmap(QPixmap::fromImage(image));
    const int cost = qMax(1, pm->width() * pm->height() * 4);
    m_cache.insert(key, pm, cost);
    Q_EMIT thumbnailReady(path);
}
