#include "hos.h"
#include "os.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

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

void hos_log_line(const char* line) { hos_log("%s", line); }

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

// A fatal error: the FATAL: line (why, and the guest lr and sp when the thread has a guest context), then the crash
// report (hos_process.c: the host and guest stacks, the registers; one report at a time), then exit 3
namespace {

[[noreturn]] void Fatal(Ctx* c, uint64_t lr, const char* why) {
    if (!hos_crash_begin()) os_exit(3);
    char stamp[160];
    char line[1400];
    log_flush();
    log_stamp(stamp, sizeof(stamp));
    stamp[std::strlen(stamp) - 2] = 0;
    if (c) {
        std::snprintf(line, sizeof(line), "%s] FATAL: %s (lr %#llx sp %#llx)\n", stamp, why,
                      static_cast<unsigned long long>(c->x[30]), static_cast<unsigned long long>(c->x[31]));
    } else if (lr) {
        std::snprintf(line, sizeof(line), "%s] FATAL: %s (lr %#llx)\n", stamp, why, static_cast<unsigned long long>(lr));
    } else {
        std::snprintf(line, sizeof(line), "%s] FATAL: %s\n", stamp, why);
    }
    std::fputs(line, stderr);
    std::fflush(stderr);
    hos_crash_report("fatal error (the FATAL: line above)", 0);
    os_exit(3);
    __builtin_unreachable();
}

}  // namespace

void hos_fatal(Ctx* c, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Fatal(c ? c : hos_ctx(), 0, buf);
}

void hos_fatal_lr(uint64_t lr, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Fatal(nullptr, lr, buf);
}

}  // extern "C"
