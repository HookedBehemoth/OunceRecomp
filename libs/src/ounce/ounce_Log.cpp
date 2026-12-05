#include "hos.h"
#include "os.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

extern "C" {

void hos_backtrace(void);
void hos_hostcall_stats(void);

}  // extern "C"

namespace {

int log_queue(const char* line) {
    (void)line;
    return 0;
}

void log_flush(void) {}

int64_t g_log_t0 = 0;
int g_log_time = -1;

__attribute__((constructor)) void log_time_start(void) { g_log_t0 = os_now_ns(); }

int log_stamp(char* out, size_t cap) {
    if (g_log_time < 0) g_log_time = setting_bool(SET_LOG_TIME);
    HosThread* self = hos_self();
    const char* name = self ? hos_thread_name(self) : "host";
    if (!g_log_time) return std::snprintf(out, cap, "[hos %s] ", name);
    return std::snprintf(out, cap, "[hos %.3f p%lld %s] ",
                         static_cast<double>(os_now_ns() - g_log_t0) / 1e9,
                         static_cast<long long>(hos_vi_present_number()), name);
}

constexpr int kLogBuf = 4096;

}  // namespace

extern "C" {

void hos_log_flush(void) { log_flush(); }

double hos_log_seconds(void) { return static_cast<double>(os_now_ns() - g_log_t0) / 1e9; }

int hos_log_switch(setting_id id) { return setting_bool(id) || setting_bool(SET_DBG_LOGALL); }

void hos_log(const char* fmt, ...) {
    char buf[kLogBuf];
    char line[kLogBuf + 128];
    va_list ap;
    va_start(ap, fmt);
    const int want = std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (want >= static_cast<int>(sizeof(buf))) buf[sizeof(buf) - 2] = '~';
    const int k = log_stamp(line, sizeof(line));
    std::snprintf(line + k, sizeof(line) - static_cast<size_t>(k), "%s\n", buf);
    if (log_queue(line)) return;
    std::fputs(line, stderr);
    std::fflush(stderr);
}

void hos_fatal(Ctx* c, const char* fmt, ...) {
    char buf[1024];
    char stamp[160];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (!c) c = hos_ctx();
    log_flush();
    log_stamp(stamp, sizeof(stamp));
    stamp[std::strlen(stamp) - 2] = 0;
    std::fprintf(stderr, "%s] FATAL: %s", stamp, buf);
    if (c) {
        std::fprintf(stderr, " (lr %#llx sp %#llx)", static_cast<unsigned long long>(c->x[30]),
                     static_cast<unsigned long long>(c->x[31]));
    }
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    hos_backtrace();
    hos_hostcall_stats();
    os_exit(3);
}

void hos_fatal_lr(uint64_t lr, const char* fmt, ...) {
    char buf[1024];
    char stamp[160];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    log_flush();
    log_stamp(stamp, sizeof(stamp));
    stamp[std::strlen(stamp) - 2] = 0;
    std::fprintf(stderr, "%s] FATAL: %s (lr %#llx)\n", stamp, buf, static_cast<unsigned long long>(lr));
    std::fflush(stderr);
    hos_backtrace();
    hos_hostcall_stats();
    os_exit(3);
}

}  // extern "C"
