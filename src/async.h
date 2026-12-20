// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QObject>
#include <QPointer>

#include <functional>
#include <utility>

// Runs blocking work (file system, network drives, Windows Shell) outside the GUI thread.
// Every access to a folder may hang for seconds when a network drive, a VPN connection or a
// cloud folder answers slowly, so nothing of that kind may run in the GUI thread.
namespace Async {

enum class Queue {
    Io,        // folder listings, drives, path checks (many threads: blocked ones only wait)
    Icons,     // shell icons (few threads, so they never starve the listings)
    Thumbnails // image previews (decoding needs the CPU: limited by the number of cores)
};

// Runs 'job' in a worker thread. COM is initialized there (apartment threaded).
void start(std::function<void()> job, Queue queue = Queue::Io);

// Runs 'fn' in the GUI thread on the next turn of the event loop.
void post(std::function<void()> fn);

// Runs 'work' in a worker thread and passes its result to 'done' in the GUI thread.
// 'done' is skipped if 'context' has been destroyed in the meantime.
template <typename Work, typename Done>
void run(QObject *context, Work work, Done done, Queue queue = Queue::Io)
{
    QPointer<QObject> guard(context);
    start([guard, work = std::move(work), done = std::move(done)]() mutable {
        auto result = work();
        post([guard, done = std::move(done), result = std::move(result)]() mutable {
            if (guard)
                done(result);
        });
    }, queue);
}

} // namespace Async
