// The thread the game's update runs on while the main thread draws the last frame (game_main,
// docs/frame-snapshot.md). One job at a time: run() hands it over, wait() until it is done.
// The Vita: a thread of its own with a 1 MB stack (the scripts recurse deeply, as the main
// thread's), on cores 1 and 2 at a priority just under the posing helpers (jobs.c) - so they
// still get their cores when the drawing hands them its pieces.
#pragma once

#include <functional>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#else
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

#include "platform.h"

namespace tt {

class UpdateWorker {
public:
    explicit UpdateWorker(std::function<void()> job) : job_(std::move(job)) {}
    ~UpdateWorker() { stop(); }

    bool start() {
#ifdef __vita__
        go_ = sceKernelCreateSema("tomi_update_go", 0, 0, 1, nullptr);
        done_ = sceKernelCreateSema("tomi_update_done", 0, 0, 1, nullptr);
        if (go_ < 0 || done_ < 0) return false;
        // (priority 0x10000102: under the helpers' 0x10000100; cores 1 and 2)
        thread_ = sceKernelCreateThread("tomi_update", entry, 0x10000102, 1024 * 1024, 0, 0x60000, nullptr);
        if (thread_ < 0) return false;
        UpdateWorker *self = this;
        if (sceKernelStartThread(thread_, sizeof self, &self) < 0) return false;
        plat_log(PLAT_LOG_INFO, "update thread: started (cores 1-2, 1 MB stack)");
#else
        thread_ = std::thread([this] { loop(); });
        plat_log(PLAT_LOG_INFO, "update thread: started");
#endif
        return true;
    }
    // the job, once, on the thread
    void run() {
        busy_ = true;
#ifdef __vita__
        sceKernelSignalSema(go_, 1);
#else
        { std::lock_guard<std::mutex> g(m_); go_ = true; }
        cv_.notify_all();
#endif
    }
    bool busy() const { return busy_; }
    // until the job is done, or `timeout_us` passed (false then)
    bool wait(unsigned timeout_us) {
        if (!busy_) return true;
#ifdef __vita__
        SceUInt t = timeout_us;
        if (sceKernelWaitSema(done_, 1, &t) < 0) return false;
#else
        std::unique_lock<std::mutex> g(m_);
        if (!cv_.wait_for(g, std::chrono::microseconds(timeout_us), [this] { return done_; })) return false;
        done_ = false;
#endif
        busy_ = false;
        return true;
    }
    void stop() {
        while (busy_) wait(100000);
#ifndef __vita__
        if (thread_.joinable()) {
            { std::lock_guard<std::mutex> g(m_); quit_ = true; }
            cv_.notify_all();
            thread_.join();
        }
#endif
        // (the Vita: the thread stays waiting; the program is ending)
    }

private:
    std::function<void()> job_;
    bool busy_ = false;   // (main thread only)
#ifdef __vita__
    SceUID go_ = -1, done_ = -1, thread_ = -1;
    static int entry(SceSize, void *argp) {
        UpdateWorker *w = *(UpdateWorker **)argp;
        for (;;) {
            sceKernelWaitSema(w->go_, 1, nullptr);
            w->job_();
            sceKernelSignalSema(w->done_, 1);
        }
        return 0;
    }
#else
    std::thread thread_;
    std::mutex m_;
    std::condition_variable cv_;
    bool go_ = false, done_ = false, quit_ = false;
    void loop() {
        for (;;) {
            {
                std::unique_lock<std::mutex> g(m_);
                cv_.wait(g, [this] { return go_ || quit_; });
                if (quit_) return;
                go_ = false;
            }
            job_();
            { std::lock_guard<std::mutex> g(m_); done_ = true; }
            cv_.notify_all();
        }
    }
#endif
};

}  // namespace tt
