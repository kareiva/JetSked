// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <QObject>

#include <memory>
#include <stop_token>

class QThread;

namespace jetsked {

/// Base class for background subsystems (feeds, updaters, calculations).
///
/// Subclasses implement run(), which executes on a dedicated QThread and must
/// return promptly once `stop.stop_requested()` is true. Cancellation is
/// cooperative and designed in from the start: upstream deadlocked on
/// uncooperative workers (AirScout 1.4.4.2). The destructor stops and joins.
///
/// Results go back to the GUI thread through queued signals declared by the
/// subclass.
class Worker : public QObject {
    Q_OBJECT

public:
    explicit Worker(QObject *parent = nullptr);
    ~Worker() override;

    Worker(const Worker &) = delete;
    Worker &operator=(const Worker &) = delete;

    /// Starts run() on a new thread. Does nothing if already running.
    void start();

    /// Requests a stop and waits for run() to return.
    void stop();

    [[nodiscard]] bool isRunning() const;

Q_SIGNALS:
    /// Emitted (from the worker thread) after run() has returned.
    void finished();

protected:
    virtual void run(std::stop_token stop) = 0;

private:
    std::unique_ptr<QThread> m_thread;
    std::stop_source m_stop;
};

} // namespace jetsked
