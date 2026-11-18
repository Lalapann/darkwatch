#pragma once
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace logx {

// Release sessions remain quiet unless explicitly enabled by the launcher.
enum class Level { Debug, Info, Warn, Error, Report };

// Release defaults to a lazy 64 KiB error report; opt-in sessions retain capped logs.
void Init(const std::string& dir, const std::string& prefix, bool append = false);
void Write(Level lv, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void Flush();
const std::string& Path();
inline bool SessionEnabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("XBE_SESSION_LOG");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    return enabled;
}

#if defined(NDEBUG) || defined(XBE_RELEASE)
inline constexpr bool kVerbose = false;
#else
inline constexpr bool kVerbose = true;
#endif

}  // namespace logx

#ifdef XBE_RELEASE
#define LOGD(...) do { if (::logx::SessionEnabled()) ::logx::Write(::logx::Level::Debug, __VA_ARGS__); } while (0)
#define LOGI(...) do { if (::logx::SessionEnabled()) ::logx::Write(::logx::Level::Info, __VA_ARGS__); } while (0)
#define LOGW(...) do { if (::logx::SessionEnabled()) ::logx::Write(::logx::Level::Warn, __VA_ARGS__); } while (0)
#define LOGR(...) do { if (::logx::SessionEnabled()) ::logx::Write(::logx::Level::Report, __VA_ARGS__); } while (0)
#define LOG_FIRST(n, ...) do { if (::logx::SessionEnabled()) { static std::atomic<int> _c{0}; \
    if (_c.fetch_add(1, std::memory_order_relaxed) < (n)) LOGI(__VA_ARGS__); } } while (0)
#else
#define LOGD(...) ::logx::Write(::logx::Level::Debug, __VA_ARGS__)
#define LOGI(...) ::logx::Write(::logx::Level::Info, __VA_ARGS__)
#define LOGW(...) ::logx::Write(::logx::Level::Warn, __VA_ARGS__)
#define LOGR(...) ::logx::Write(::logx::Level::Report, __VA_ARGS__)

// logs only the first n times a call site is reached
#define LOG_FIRST(n, ...)                                  \
    do {                                                   \
        static std::atomic<int> _c{0};                     \
        if (_c.fetch_add(1, std::memory_order_relaxed) < (n)) LOGI(__VA_ARGS__); \
    } while (0)
#endif
#define LOGE(...) ::logx::Write(::logx::Level::Error, __VA_ARGS__)
