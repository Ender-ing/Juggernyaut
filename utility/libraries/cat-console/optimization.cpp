/**
 * @brief
 * Include all used report headers
**/

#include "include/console/optimization.hpp"

// C++ headers
#include <chrono>
#include <cstdio>

#ifdef _WIN32
#   ifndef WIN32_LEAN_AND_MEAN
#       define WIN32_LEAN_AND_MEAN
#   endif
#   ifndef NOMINMAX
#       define NOMINMAX
#   endif
#   include <windows.h>
#   include <fcntl.h>
#   include <io.h>
#   ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#       define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#   endif
#   ifndef DISABLE_NEWLINE_AUTO_RETURN
#       define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#   endif
#else
#   include <unistd.h>
#endif

namespace Console {
    namespace Optimization {
        namespace Helper {
            // 64 KiB stream buffers (live responsiveness is governed by `responsiveFlush`)
            constexpr std::size_t kStreamBufferBytes = 64u * 1024u;

            // Frame-paced flush intervals so bursts coalesce into bulk writes without stalling live output
            constexpr std::uint64_t kTtyFlushIntervalNs  = 16'000'000u; // ~60 Hz (16 ms)
            constexpr std::uint64_t kPipeFlushIntervalNs = 50'000'000u; //  20 Hz (50 ms)

            // Static BSS buffers outlive `atexit` destructors if streams flush during process teardown
            alignas(64) char outBuffer[kStreamBufferBytes];
            alignas(64) char errBuffer[kStreamBufferBytes];

            bool buffersConfigured = false;
            std::atomic<bool> interactiveOutput{true};
            std::atomic<bool> hasFlushed{false};
            std::atomic<bool> pendingFlush{false};
            std::atomic<std::uint64_t> lastFlushTickNs{0u};

            #ifdef _WIN32
            struct WinStreamState {
                int fd = -1;
                int prevTranslationMode = -1;
                HANDLE consoleHandle = INVALID_HANDLE_VALUE;
                DWORD prevConsoleMode = 0u;
                bool hasConsoleMode = false;
            };

            WinStreamState savedOutState{};
            WinStreamState savedErrState{};
            UINT savedOutputCp = 0u;
            bool hasSavedOutputCp = false;
            bool winStreamsConfigured = false;

            [[nodiscard]] bool configureWinConsoleStream(std::FILE *stream, WinStreamState &state) noexcept {
                if (stream == nullptr) {
                    return false;
                }
                const int fd = ::_fileno(stream);
                if (fd < 0 || ::_isatty(fd) == 0) {
                    return false;
                }

                const intptr_t rawHandle = ::_get_osfhandle(fd);
                if (rawHandle == -1) {
                    return false;
                }
                const HANDLE handle = reinterpret_cast<HANDLE>(rawHandle);
                DWORD mode = 0u;
                if (::GetConsoleMode(handle, &mode) == 0) {
                    return false;
                }

                state.fd = fd;
                state.consoleHandle = handle;
                state.prevConsoleMode = mode;
                state.hasConsoleMode = true;

                // Enable VT colors and let the console driver expand '\n' -> CRLF natively
                const DWORD desiredMode = (mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)
                                        & ~static_cast<DWORD>(DISABLE_NEWLINE_AUTO_RETURN);
                (void)::SetConsoleMode(handle, desiredMode);

                // Bypass UCRT's _O_TEXT 1-wchar-at-a-time WriteConsoleW loop (`write_double_translated_ansi_nolock`)
                state.prevTranslationMode = ::_setmode(fd, _O_BINARY);
                return true;
            }

            void restoreWinConsoleStream(WinStreamState &state) noexcept {
                if (state.fd >= 0 && state.prevTranslationMode != -1) {
                    (void)::_setmode(state.fd, state.prevTranslationMode);
                    state.prevTranslationMode = -1;
                }
                if (state.hasConsoleMode && state.consoleHandle != INVALID_HANDLE_VALUE) {
                    (void)::SetConsoleMode(state.consoleHandle, state.prevConsoleMode);
                    state.hasConsoleMode = false;
                }
                state.fd = -1;
                state.consoleHandle = INVALID_HANDLE_VALUE;
            }
            #else
            [[nodiscard]] bool isStreamInteractive(std::FILE *stream) noexcept {
                if (stream == nullptr) {
                    return false;
                }
                const int fd = ::fileno(stream);
                return fd >= 0 && ::isatty(fd) != 0;
            }
            #endif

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
                (void)std::setvbuf(stdout, Helper::outBuffer, _IOFBF, Helper::kStreamBufferBytes);
                (void)std::setvbuf(stderr, Helper::errBuffer, _IOFBF, Helper::kStreamBufferBytes);
                Helper::buffersConfigured = true;
            } else {
                Helper::flushAllStreams();
            }

            #ifdef _WIN32
            if (!Helper::winStreamsConfigured) {
                const UINT cp = ::GetConsoleOutputCP();
                if (cp != 0u && cp != CP_UTF8) {
                    Helper::savedOutputCp = cp;
                    Helper::hasSavedOutputCp = (::SetConsoleOutputCP(CP_UTF8) != 0);
                }
                const bool outIsTty = Helper::configureWinConsoleStream(stdout, Helper::savedOutState);
                const bool errIsTty = Helper::configureWinConsoleStream(stderr, Helper::savedErrState);
                Helper::interactiveOutput.store(outIsTty || errIsTty, std::memory_order_relaxed);
                Helper::winStreamsConfigured = true;
            }
            #else
            const bool outIsTty = Helper::isStreamInteractive(stdout);
            const bool errIsTty = Helper::isStreamInteractive(stderr);
            Helper::interactiveOutput.store(outIsTty || errIsTty, std::memory_order_relaxed);
            #endif

            // Change flushing behaviour
            std::cout << std::nounitbuf;
            std::clog << std::nounitbuf;

            // Sever the input channel
            std::cin.tie(nullptr);
        }

        void revert() {
            // Flush all channels before restoring translation/console modes
            safetyCheck();

            #ifdef _WIN32
            if (Helper::winStreamsConfigured) {
                // Restore in reverse order in case stdout and stderr share one console buffer
                Helper::restoreWinConsoleStream(Helper::savedErrState);
                Helper::restoreWinConsoleStream(Helper::savedOutState);
                if (Helper::hasSavedOutputCp) {
                    (void)::SetConsoleOutputCP(Helper::savedOutputCp);
                    Helper::hasSavedOutputCp = false;
                }
                Helper::winStreamsConfigured = false;
            }
            #endif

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
