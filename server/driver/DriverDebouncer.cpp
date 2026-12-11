/**
 * @brief
 * Non-blocking background debouncer for JugDriver
 * (NOTE: I ain't got no idea how this works exactly, Gemini did it TT)
**/

#include "DriverDebouncer.hpp"

#ifdef JUG_USE_MIMALLOC
#include <mimalloc.h>
#endif

namespace Driver {
    DriverDebouncer::DriverDebouncer(JugDriver& driver)
        : driverPtr(&driver) {
        #ifdef JUG_USE_MIMALLOC
            mi_option_set(mi_option_purge_delay, 1000);
        #endif
        worker = std::thread([this]() {
            constexpr auto pollDelay = std::chrono::milliseconds(100);
            constexpr auto idleRelaxDelay = std::chrono::seconds(4); // inactivity window
            bool needsMemoryRelax = false;
            while (!shutdown.load(std::memory_order_acquire)) {
                std::unique_lock<std::mutex> lock(mtx);
                if (needsMemoryRelax && !pending) {
                    // Wait up to idleRelaxDelay for new edits before purging
                    const bool wokeForEvent = cv.wait_for(lock, idleRelaxDelay, [this] {
                        return pending || shutdown.load(std::memory_order_acquire);
                    });
                    if (shutdown.load(std::memory_order_acquire)) return;
                    if (!wokeForEvent) {
                        // Quiet window elapsed: purge unused pages once, then sleep indefinitely
                        needsMemoryRelax = false;
                        lock.unlock();
                        #ifdef JUG_USE_MIMALLOC
                            mi_collect(true);
                        #endif
                        continue;
                    }
                } else {
                    // Sleep with 0% CPU until a trigger is pending or we shut down
                    cv.wait(lock, [this] {
                        return pending || shutdown.load(std::memory_order_acquire);
                    });
                    if (shutdown.load(std::memory_order_acquire)) return;
                }

                // Wait up to pollDelay-time have passed since the LAST trigger() call
                auto now = std::chrono::steady_clock::now();
                do {
                    cv.wait_until(lock, triggerTime);
                    if (shutdown.load(std::memory_order_acquire)) return;
                    now = std::chrono::steady_clock::now();
                    if (!allowRuns.load(std::memory_order_acquire) && now >= triggerTime) {
                        triggerTime += pollDelay;
                    }
                } while (now < triggerTime);

                // Quiet window elapsed! Clear pending flag and unlock BEFORE running
                pending = false;
                lock.unlock();

                // Run JugDriver on this background thread
                driverPtr->run();
                needsMemoryRelax = true;
            }
        });
    }

    DriverDebouncer::~DriverDebouncer() {
        {
            std::lock_guard<std::mutex> lock(mtx);
            shutdown.store(true, std::memory_order_release);
        }
        cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void DriverDebouncer::trigger() {
        {
            std::lock_guard<std::mutex> lock(mtx);
            triggerTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
            pending = true;
        }
        cv.notify_one();
    }
}
