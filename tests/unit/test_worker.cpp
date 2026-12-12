// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/worker.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>

namespace {
class Spinner : public jetsked::Worker {
public:
    std::atomic<int> iterations{0};
    std::atomic<bool> sawStop{false};
    ~Spinner() override { stop(); }

protected:
    void run(std::stop_token stop) override
    {
        while (!stop.stop_requested()) {
            ++iterations;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        sawStop = true;
    }
};
} // namespace

TEST_CASE("worker runs until stopped", "[core][worker]")
{
    Spinner w;
    w.start();
    CHECK(w.isRunning());
    while (w.iterations < 5)
        std::this_thread::yield();
    w.stop();
    CHECK_FALSE(w.isRunning());
    CHECK(w.sawStop);
}

TEST_CASE("worker can be restarted", "[core][worker]")
{
    Spinner w;
    w.start();
    w.stop();
    w.sawStop = false;
    w.start();
    w.stop();
    CHECK(w.sawStop);
}

TEST_CASE("destroying a running worker stops it", "[core][worker]")
{
    auto w = std::make_unique<Spinner>();
    w->start();
    w.reset(); // must not hang or crash
    SUCCEED();
}
