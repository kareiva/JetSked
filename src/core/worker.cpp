// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/worker.h"

#include "jetsked/core/logging.h"

#include <QThread>

namespace jetsked {

Worker::Worker(QObject *parent) : QObject(parent) {}

Worker::~Worker()
{
    // Subclass parts are already destroyed here, so run() must not be running:
    // subclasses with state used by run() should call stop() in their own destructor.
    stop();
}

void Worker::start()
{
    if (isRunning())
        return;
    m_stop = std::stop_source{};
    m_thread.reset(QThread::create([this, token = m_stop.get_token()] {
        run(token);
        Q_EMIT finished();
    }));
    m_thread->setObjectName(metaObject()->className());
    m_thread->start();
}

void Worker::stop()
{
    if (!m_thread)
        return;
    m_stop.request_stop();
    if (!m_thread->wait(QDeadlineTimer(30'000)))
        qCWarning(jetsked_core) << "worker" << metaObject()->className()
                                << "did not stop within 30 s; waiting";
    m_thread->wait();
    m_thread.reset();
}

bool Worker::isRunning() const
{
    return m_thread && m_thread->isRunning();
}

} // namespace jetsked
