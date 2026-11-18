#include "core/log.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace logx {

static std::mutex g_mutex;
static FILE* g_file = nullptr;
static std::string g_path;
static auto g_start = std::chrono::steady_clock::now();
#ifdef XBE_RELEASE
static size_t g_error_bytes = 0;
constexpr size_t kErrorLimit = 64 * 1024;
#endif

constexpr int kKeep = 30;

// the run number of prefix_NNN.log, 0 for another name
static int RunNumber(const fs::path& file, const std::string& prefix) {
    std::string name = file.filename().string();
    if (file.extension() != ".log" || name.size() <= prefix.size() + 1 || name.compare(0, prefix.size() + 1, prefix + "_"))
        return 0;
    return std::atoi(name.c_str() + prefix.size() + 1);
}

void Init(const std::string& dir, const std::string& prefix, bool append) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const char* override_dir = SessionEnabled() ? std::getenv("XBE_SESSION_LOG_DIR") : nullptr;
    const fs::path directory = override_dir && *override_dir ? fs::u8path(override_dir) : fs::path(dir);
#ifdef XBE_RELEASE
    // Successful sessions create no log. An error replaces one capped report.
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
    g_error_bytes = 0;
    g_path = (fs::path(dir) / (prefix + "-error.log")).string();
    if (!SessionEnabled()) return;
#endif
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (!kVerbose && !SessionEnabled()) {
        g_path = (fs::path(dir) / (prefix + ".log")).string();
        g_file = std::fopen(g_path.c_str(), append ? "a" : "w");
        return;
    }
    std::vector<std::pair<int, fs::path>> runs;
    const std::string session_prefix = SessionEnabled() ? prefix + "-session" : prefix;
    for (const auto& e : fs::directory_iterator(directory, ec))
        if (int n = RunNumber(e.path(), session_prefix)) runs.emplace_back(n, e.path());
    std::sort(runs.begin(), runs.end());
    for (size_t i = 0; i + kKeep <= runs.size(); i++) fs::remove(runs[i].second, ec);
    char name[256];
    std::snprintf(name, sizeof(name), "%s_%03d.log", session_prefix.c_str(), runs.empty() ? 1 : runs.back().first + 1);
    g_path = (directory / name).string();
    g_file = std::fopen(g_path.c_str(), "w");
}

const std::string& Path() { return g_path; }

void Write(Level lv, const char* fmt, ...) {
#ifdef XBE_RELEASE
    if (!SessionEnabled()) {
        if (lv != Level::Error) return;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_error_bytes >= kErrorLimit) return;
        char msg[4096];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(msg, sizeof(msg), fmt, ap);
        va_end(ap);
        char line[4120];
        int n = std::snprintf(line, sizeof(line), "error: %s\n", msg);
        const size_t bytes = std::min({size_t(std::max(n, 0)), sizeof(line) - 1, kErrorLimit - g_error_bytes});
        if (!g_file && !g_path.empty()) {
            std::error_code ec;
            fs::create_directories(fs::path(g_path).parent_path(), ec);
            g_file = std::fopen(g_path.c_str(), "wb");
        }
        if (g_file) { std::fwrite(line, 1, bytes, g_file); std::fflush(g_file); }
        g_error_bytes += bytes;
        return;
    }
#endif
    if (!kVerbose && !SessionEnabled() && lv < Level::Error) return;
    char msg[4096];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    static const char* names[] = {"debug", "info", "warn", "error", "info"};
    auto tid = std::hash<std::thread::id>()(std::this_thread::get_id()) & 0xFFFF;
    std::lock_guard<std::mutex> lock(g_mutex);
    char line[4300];
    int n = (kVerbose || SessionEnabled()) ? std::snprintf(line, sizeof(line), "[%9.3f] [%s] [t%04zx] %s\n", t, names[int(lv)], size_t(tid), msg)
                     : std::snprintf(line, sizeof(line), "[%9.3f] %s%s\n", t, lv == Level::Error ? "error: " : "", msg);
    n = std::min(n, int(sizeof(line)) - 1);
#ifdef XBE_RELEASE
    constexpr size_t kSessionLimit = 64 * 1024 * 1024;
    if (g_error_bytes >= kSessionLimit) return;
    g_error_bytes += size_t(n);
#endif
    if (g_file) {
        std::fwrite(line, 1, size_t(n), g_file);
        if (lv >= Level::Warn || SessionEnabled()) std::fflush(g_file);
#ifdef XBE_RELEASE
        if (g_error_bytes >= kSessionLimit) {
            std::fputs("Session log reached 64 MiB; further messages omitted. Restart to record another session.\n", g_file);
            std::fflush(g_file);
        }
#endif
    }
#ifndef XBE_RELEASE
    std::fwrite(line, 1, size_t(n), stderr);
#endif
}

void Flush() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) std::fflush(g_file);
}

}  // namespace logx
