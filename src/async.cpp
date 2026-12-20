// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "async.h"

#include <QCoreApplication>
#include <QRunnable>
#include <QThreadPool>

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#endif

namespace Async {

namespace {

// The pools are never destroyed: a worker may still wait for an unreachable network drive
// when Grapple quits, and the destructor of QThreadPool would wait for it.
QThreadPool *pool(Queue queue)
{
    static QThreadPool *const io = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(24);
        p->setExpiryTimeout(30000);
        return p;
    }();
    static QThreadPool *const icons = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(4);
        p->setExpiryTimeout(30000);
        return p;
    }();
    return queue == Queue::Icons ? icons : io;
}

} // namespace

void start(std::function<void()> job, Queue queue)
{
    pool(queue)->start(QRunnable::create([job = std::move(job)]() mutable {
#ifdef Q_OS_WIN
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
#endif
        job();
        job = nullptr; // release the captures before COM is shut down
#ifdef Q_OS_WIN
        if (SUCCEEDED(init))
            CoUninitialize();
#endif
    }));
}

void post(std::function<void()> fn)
{
    QCoreApplication *app = QCoreApplication::instance();
    if (!app)
        return; // shutting down
    QMetaObject::invokeMethod(app, std::move(fn), Qt::QueuedConnection);
}

} // namespace Async
