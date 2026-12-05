/**
 * @brief
 * Include all used report headers
**/

#include "include/console/optimization.hpp"

// C++ headers
#include <chrono>
#include <cstdio>
#ifdef _WIN32
#   include <io.h>
#else
#   include <unistd.h>
#endif

namespace Console {
    namespace Optimization {
        namespace Helper {
            // 16 KiB for interactive terminals; 64 KiB when piped/redirected (CI, Ninja, log files)
            constexpr std::size_t kTtyBufferBytes  = 16u * 1024u;
            constexpr std::size_t kPipeBufferBytes = 64u * 1024u;

            // Frame-paced flush intervals so bursts coalesce into full buffer writes without stalling live output
            constexpr std::uint64_t kTtyFlushIntervalNs  = 16'000'000u; // ~60 Hz (16 ms)
            constexpr std::uint64_t kPipeFlushIntervalNs = 50'000'000u; //  20 Hz (50 ms)

            // Static BSS buffers outlive `atexit` destructors if streams flush during process teardown
            alignas(64) char outBuffer[kPipeBufferBytes];
            alignas(64) char errBuffer[kPipeBufferBytes];

            bool buffersConfigured = false;
            std::atomic<bool> interactiveOutput{true};
            std::atomic<bool> hasFlushed{false};
            std::atomic<bool> pendingFlush{false};
            std::atomic<std::uint64_t> lastFlushTickNs{0u};

            [[nodiscard]] bool isStreamInteractive(std::FILE *stream) noexcept {
                if (stream == nullptr) {
                    return false;
                }
                #ifdef _WIN32
                    const int fd = ::_fileno(stream);
                    return fd >= 0 && ::_isatty(fd) != 0;
                #else
                    const int fd = ::fileno(stream);
                    return fd >= 0 && ::isatty(fd) != 0;
                #endif
            }

            [[nodiscard]] std::uint64_t steadyNowNs() noexcept {
                const auto elapsed = std::chrono::steady_clock::now().time_since_epoch();
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
                return ns > 0 ? static_cast<std::uint64_t>(ns) : 0u;
            }

            void flushAllStreams() {
                std::cout.flush();
                std::clog.flush();
                (void)std::fflush(stdout);
                (void)std::fflush(stderr);
            }
        }

        void optimize() {
            // Configure stream buffers once prior to stream I/O (ISO C11 7.21.5.6)
            if (!Helper::buffersConfigured) {
                const bool outIsTty = Helper::isStreamInteractive(stdout);
                const bool errIsTty = Helper::isStreamInteractive(stderr);
                Helper::interactiveOutput.store(outIsTty || errIsTty, std::memory_order_relaxed);

                const std::size_t outSize = outIsTty ? Helper::kTtyBufferBytes : Helper::kPipeBufferBytes;
                const std::size_t errSize = errIsTty ? Helper::kTtyBufferBytes : Helper::kPipeBufferBytes;

                (void)std::setvbuf(stdout, Helper::outBuffer, _IOFBF, outSize);
                (void)std::setvbuf(stderr, Helper::errBuffer, _IOFBF, errSize);
                Helper::buffersConfigured = true;
            } else {
                Helper::flushAllStreams();
            }

            // Change flushing behaviour
            std::cout << std::nounitbuf;
            std::clog << std::nounitbuf;

            // Sever the input channel
            std::cin.tie(nullptr);
        }

        void revert() {
            // Flush all channels (keep static BSS buffers attached; re-calling std::setvbuf
            // after stream I/O has occurred is undefined behaviour in ISO C)
            safetyCheck();

            // Reconnect input channel
            std::cin.tie(&std::cout);
        }

        void safetyCheck() {
            Helper::pendingFlush.store(false, std::memory_order_release);
            Helper::flushAllStreams();
            Helper::lastFlushTickNs.store(Helper::steadyNowNs(), std::memory_order_relaxed);
            Helper::hasFlushed.store(true, std::memory_order_relaxed);
        }

        void responsiveFlush(bool force) {
            if (force || !Helper::hasFlushed.load(std::memory_order_relaxed)) {
                safetyCheck();
                return;
            }

            const std::uint64_t nowNs = Helper::steadyNowNs();
            const std::uint64_t intervalNs = Helper::interactiveOutput.load(std::memory_order_relaxed)
                ? Helper::kTtyFlushIntervalNs
                : Helper::kPipeFlushIntervalNs;

            std::uint64_t prevNs = Helper::lastFlushTickNs.load(std::memory_order_relaxed);
            if (nowNs > prevNs && (nowNs - prevNs) >= intervalNs) {
                if (Helper::lastFlushTickNs.compare_exchange_strong(
                        prevNs, nowNs, std::memory_order_relaxed, std::memory_order_relaxed)) {
                    Helper::pendingFlush.store(false, std::memory_order_release);
                    Helper::flushAllStreams();
                    return;
                }
            }

            Helper::pendingFlush.store(true, std::memory_order_release);
        }

        void flushPending() {
            if (Helper::pendingFlush.load(std::memory_order_acquire)) {
                safetyCheck();
            }
        }
    }
}
