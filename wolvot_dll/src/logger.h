#pragma once
// ============================================================
// logger.h — File logger that also mirrors every line to
// OutputDebugStringA so a DebugView session sees output even when
// the DLL has no write permission to its own folder (common with
// kernel and manual-map injectors).
// ============================================================

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <string>

namespace wolvot {

class Logger {
public:
    static Logger& get() {
        static Logger instance;
        return instance;
    }

    // Tries `preferred_path` first; if that fails (read-only folder
    // is the usual reason), falls back to %TEMP%\wolvot_log.txt, then
    // C:\wolvot_log.txt. Always succeeds at least for the
    // OutputDebugString channel.
    bool init(const char* preferred_path) {
        std::lock_guard<std::mutex> lock(mtx_);
        if (file_) { fclose(file_); file_ = nullptr; }

        const char* tried[3] = { preferred_path, nullptr, nullptr };
        char temp_path[MAX_PATH] = {};
        char fallback_temp[MAX_PATH] = {};
        if (GetTempPathA(MAX_PATH, temp_path) > 0) {
            std::snprintf(fallback_temp, sizeof(fallback_temp),
                          "%swolvot_log.txt", temp_path);
            tried[1] = fallback_temp;
        }
        const char* fallback_root = "C:\\wolvot_log.txt";
        tried[2] = fallback_root;

        for (int i = 0; i < 3; ++i) {
            if (!tried[i] || !tried[i][0]) continue;
            file_ = fopen(tried[i], "w");
            if (file_) {
                std::strncpy(active_path_, tried[i], sizeof(active_path_) - 1);
                char msg[MAX_PATH + 64];
                std::snprintf(msg, sizeof(msg),
                              "[wolvot] log file opened: %s\n", active_path_);
                OutputDebugStringA(msg);
                return true;
            } else {
                char msg[MAX_PATH + 64];
                std::snprintf(msg, sizeof(msg),
                              "[wolvot] log open FAILED: %s\n", tried[i]);
                OutputDebugStringA(msg);
            }
        }
        OutputDebugStringA("[wolvot] all log paths failed; using DebugString only\n");
        return false;
    }

    void log(const char* fmt, ...) {
        std::lock_guard<std::mutex> lock(mtx_);

        // Build the whole line — including "[wolvot] " prefix — in a
        // single buffer so DebugView keeps it as one event and so a
        // *wolvot* filter matches every line.
        char buf[1100];
        const char prefix[] = "[wolvot] ";
        const size_t plen = sizeof(prefix) - 1;
        std::memcpy(buf, prefix, plen);

        va_list args;
        va_start(args, fmt);
        int n = std::vsnprintf(buf + plen, sizeof(buf) - plen - 2, fmt, args);
        va_end(args);
        if (n < 0) n = 0;
        size_t total = plen + (size_t)n;
        if (total > sizeof(buf) - 2) total = sizeof(buf) - 2;
        buf[total]     = '\n';
        buf[total + 1] = '\0';

        // Mirror to debugger — single call keeps DebugView output clean.
        OutputDebugStringA(buf);

        if (file_) {
            fputs(buf, file_);
            fflush(file_);
        }

        // Mirror to stdout — visible in the AllocConsole window if
        // console.cpp has attached one. No-op otherwise.
        fputs(buf, stdout);
        fflush(stdout);
    }

    const char* active_path() const { return active_path_; }

    void close() {
        std::lock_guard<std::mutex> lock(mtx_);
        if (file_) {
            fclose(file_);
            file_ = nullptr;
        }
    }

    ~Logger() { close(); }

private:
    Logger() = default;
    FILE* file_ = nullptr;
    char  active_path_[MAX_PATH] = {};
    std::mutex mtx_;
};

#define LOG(fmt, ...) wolvot::Logger::get().log(fmt, ##__VA_ARGS__)

} // namespace wolvot
