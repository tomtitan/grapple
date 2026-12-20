// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "iconloader.h"
#include "async.h"

#include <QFileIconProvider>
#include <QFileInfo>
#include <QPixmap>
#include <QTimer>

namespace IconLoader {

QList<QImage> loadImages(const QString &path, const QList<int> &sizes)
{
    QList<QImage> images;
    // The icon returned by the provider is lazy: the shell is only asked when a pixmap is
    // requested. Do that here, so that painting in the GUI thread never has to.
    const QIcon icon = QFileIconProvider().icon(QFileInfo(path));
    if (icon.isNull())
        return images;
    for (const int size : sizes) {
        const QPixmap pm = icon.pixmap(QSize(size, size), 1.0);
        if (!pm.isNull())
            images << pm.toImage();
    }
    return images;
}

QIcon toIcon(const QList<QImage> &images)
{
    QIcon icon;
    for (const QImage &image : images) {
        if (!image.isNull())
            icon.addPixmap(QPixmap::fromImage(image));
    }
    return icon;
}

} // namespace IconLoader

namespace {

struct IconResult
{
    QList<QImage> images;
    bool skipped = false;
};

} // namespace

IconCache::IconCache(QObject *parent)
    : QObject(parent)
    , m_generation(std::make_shared<std::atomic<int>>(0))
{
    // Many icons arrive within a short time: tell the view once for all of them.
    m_notifyTimer = new QTimer(this);
    m_notifyTimer->setSingleShot(true);
    m_notifyTimer->setInterval(30);
    connect(m_notifyTimer, &QTimer::timeout, this, &IconCache::iconsChanged);
}

int IconCache::bucketFor(int size)
{
    if (size <= 16)
        return 16;
    if (size <= 32)
        return 32;
    if (size <= 48)
        return 48;
    return 256;
}

QIcon IconCache::icon(const QString &key, const QString &path, int size, const QIcon &placeholder)
{
    const int bucket = bucketFor(size);
    const QString cacheKey = key + QLatin1Char('|') + QString::number(bucket);
    const auto it = m_icons.constFind(cacheKey);
    if (it != m_icons.constEnd())
        return *it;

    if (!m_pending.contains(cacheKey)) {
        m_pending.insert(cacheKey);
        const int generation = m_generation->load();
        const QList<int> sizes = bucket == 16 ? QList<int>{16} : QList<int>{16, bucket};
        const std::shared_ptr<std::atomic<int>> current = m_generation;
        Async::run(this, [path, sizes, generation, current]() {
            IconResult r;
            if (current->load() != generation)
                r.skipped = true; // the folder has been left before this request was started
            else
                r.images = IconLoader::loadImages(path, sizes);
            return r;
        }, [this, cacheKey, placeholder, generation](const IconResult &r) {
            if (generation == m_generation->load())
                m_pending.remove(cacheKey);
            if (r.skipped)
                return;
            const QIcon loaded = IconLoader::toIcon(r.images);
            // Keep the placeholder if the shell has no icon, so it is not asked again and again.
            m_icons.insert(cacheKey, loaded.isNull() ? placeholder : loaded);
            if (!loaded.isNull() && !m_notifyTimer->isActive())
                m_notifyTimer->start();
        }, Async::Queue::Icons);
    }

    // Until the icon arrives: the same icon in another size if it is known, else the placeholder.
    for (const int other : {256, 48, 32, 16}) {
        if (other == bucket)
            continue;
        const auto alt = m_icons.constFind(key + QLatin1Char('|') + QString::number(other));
        if (alt != m_icons.constEnd())
            return *alt;
    }
    return placeholder;
}

void IconCache::cancelPending()
{
    // Running requests still deliver their icon (it stays valid); the others are skipped
    // and requested again when their item is painted.
    ++*m_generation;
    m_pending.clear();
}
