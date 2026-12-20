// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "thumbnailprovider.h"
#include "async.h"

#include <QImageReader>

ThumbnailProvider::ThumbnailProvider(QObject *parent)
    : QObject(parent)
    , m_generation(std::make_shared<std::atomic<int>>(0))
{
    m_cache.setMaxCost(256 * 1024 * 1024); // cost = bytes of the pixmaps
}

ThumbnailProvider::~ThumbnailProvider()
{
    // Never wait for the workers: one of them may be reading an image from a slow network
    // drive. Requests not started yet skip their work; running ones find the provider gone.
    ++*m_generation;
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
    const int generation = m_generation->load();
    const std::shared_ptr<std::atomic<int>> current = m_generation;
    Async::run(this, [path, bucket, generation, current]() {
        QImage image;
        if (current->load() != generation)
            return image;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QSize sz = reader.size();
        if (sz.isValid() && (sz.width() > bucket || sz.height() > bucket)) {
            sz.scale(bucket, bucket, Qt::KeepAspectRatio);
            reader.setScaledSize(sz.expandedTo(QSize(1, 1)));
        }
        image = reader.read();
        if (!image.isNull() && (image.width() > bucket || image.height() > bucket))
            image = image.scaled(bucket, bucket, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return image;
    }, [this, key, path, generation](const QImage &image) { onLoaded(key, path, image, generation); },
               Async::Queue::Thumbnails);
    return QPixmap();
}

void ThumbnailProvider::cancelPending()
{
    ++*m_generation;
    m_pending.clear();
}

void ThumbnailProvider::onLoaded(const QString &key, const QString &path, const QImage &image, int generation)
{
    if (generation != m_generation->load())
        return; // cancelled; requested again when the item is painted
    m_pending.remove(key);
    if (image.isNull()) {
        m_failed.insert(key);
        return;
    }
    auto *pm = new QPixmap(QPixmap::fromImage(image));
    const int cost = qMax(1, pm->width() * pm->height() * 4);
    m_cache.insert(key, pm, cost);
    Q_EMIT thumbnailReady(path);
}
