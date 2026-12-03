/* Game patch: the renderer rewrite (hr/) in the game's process (docs/graphics/hr-in-process.md). With hr.host=1, at the
   first present hookshot_hrhost.so (hrhost/) is loaded and hr is set up on a thread of its own: its own Vulkan device,
   the game's RomFS, the game folder's prepared texture store, and hr's cache in the game folder's hr_cache. Every 600
   presents its state is logged. With hr.mirror=1 (model_mirror.c) the module is loaded at the first model event
   instead, from that event's thread, and hr's device is set up only with hr.host. With both off (the default) nothing
   is loaded. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "hos.h"
#include "hos_paths.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "../../../hrhost/hr_host.h"

extern const char *hos_romfs_dir;   /* (nn_fs.c) */
extern volatile int64_t hos_present_count;   /* (display.c) */
const hr_host_api *frame_spine_started(void);   /* (frame_spine.c) NULL: the game's own frame runs */

/* (renderer/vk_fence.cpp) the renderer's compare sink */
void gpu_compare_sink(void (*target)(const hr_cmp_target *), void (*done)(int64_t));

static const hr_host_api *volatile m_api;   /* (the module's table, from its constructor at os_lib_open) */
static os_lib *m_lib;
static char m_dir[OS_PATH_MAX];   /* (the game folder, with a trailing '/') */
static char m_romfs[OS_PATH_MAX], m_store[OS_PATH_MAX], m_cache[OS_PATH_MAX];
static hr_host_args m_args;

/* (hr_host.h HR_HOST_EXE_IMPORTS: what the module calls in the executable; exported, ounce/builder link.rs) */
void hr_host_log(const char *line) { hos_log("%s", line); }
void hr_host_register(const hr_host_api *api) { __atomic_store_n(&m_api, api, __ATOMIC_RELEASE); }
/* (HR_COMPARE_EXIT=1: hr ends the process once its compare report is written; the log flushed first) */
static void quit_now(int code) {
    hos_log("hr host: the compare report is written: the run ends here (HR_COMPARE_EXIT)");
    hos_log_flush();
    _exit(code);
}
/* (hr.compare: hr's comparator configured with the setting pair the renderer reads too, and the renderer's sink
   (renderer/vk_fence.cpp gpu_compare_sink) given hr's two entries: the game's targets of that frame, then done) */
static void compare_wire(void) {
    const char *p = setting_str(SET_HR_COMPARE);
    if (!p || !*p) return;
    m_api->cmp_config(atoll(p), setting_int(SET_HR_COMPARE_EVERY), "");
    gpu_compare_sink(m_api->cmp_game_target, m_api->cmp_game_done);
    hos_log("hr host: compare: at present %s, every %d; the renderer's sink wired", p, (int)setting_int(SET_HR_COMPARE_EVERY));
}
static void init_thread(void *arg) {
    (void)arg;
    const int64_t t0 = os_now_ns();
    const int r = m_api->init(&m_args);
    hos_log("hr host: init %s after %.0f ms", r ? "failed" : "done", (double)(os_now_ns() - t0) / 1e6);
    if (!r) compare_wire();
}
/* the game folder (the executable's, hos_paths.h), with a trailing '/' */
static int game_dir(char *out, size_t cap) {
    const uint32_t n = hos_game_path_a(out, (uint32_t)cap);
    if (!n || n >= cap) return 0;
    char *slash = strrchr(out, '/');
    if (!slash) return 0;
    slash[1] = 0;
    return 1;
}
/* (once: the module opened and its entries found; m_lib stays NULL when that failed) */
static void module_open(void *arg) {
    (void)arg;
    char dir[OS_PATH_MAX], lib[OS_PATH_MAX];
    if (!game_dir(dir, sizeof dir)) {
        hos_log("hr host: no game folder");
        return;
    }
    /* (the default: the checkout's zoo build; a development game folder is <checkout>/work/<game>/game) */
    const char *set = setting_str(SET_HR_HOST_LIB);
    if (set && *set) snprintf(lib, sizeof lib, "%s", set);
    else snprintf(lib, sizeof lib, "%s../../../build/zoo/hrhost/hookshot_hrhost.so", dir);
    os_lib *m = os_lib_open(lib);
    if (!m) {
        hos_log("hr host: %s did not load (meson compile -C build/zoo hookshot_hrhost)", lib);
        return;
    }
    const hr_host_api *api = __atomic_load_n(&m_api, __ATOMIC_ACQUIRE);
    if (!api || api->size != sizeof(hr_host_api)) {
        hos_log("hr host: %s %s", lib, api ? "is of another build (its table's size differs)" : "registered no table (hr_host_register)");
        m_api = NULL;
        return;
    }
    snprintf(m_dir, sizeof m_dir, "%s", dir);
    hos_log("hr host: loaded %s", lib);
    m_lib = m;
}
/* (hr_host.c's own declarations in patches.h: the module, loaded once from any thread, and its table; NULL when it did
   not load. model_mirror.c still finds its entries by name in the module until its own conversion) */
const hr_host_api *hr_host_table(void) { return hr_host_module() ? m_api : NULL; }
os_lib *hr_host_module(void) {
    static os_once once;
    os_once_run(&once, module_open, NULL);
    return m_lib;
}
static int load(void) {
    if (!hr_host_module()) return 0;
    const char *dir = m_dir;
    snprintf(m_romfs, sizeof m_romfs, "%s", hos_romfs_dir ? hos_romfs_dir : "");
    snprintf(m_store, sizeof m_store, "%sprepared/tex", dir);
    snprintf(m_cache, sizeof m_cache, "%shr_cache", dir);
    os_mkdir(m_cache);
    m_args.size = sizeof m_args;
    m_args.romfs = m_romfs, m_args.store = m_store, m_args.cache = m_cache;
    m_args.validate = setting_bool(SET_HR_HOST_VALIDATE);
    m_args.mirror_draw = setting_bool(SET_HR_MIRROR_DRAW) && setting_int(SET_HR_MIRROR) > 0;
    m_args.log = NULL;   /* (the module logs through the executable's hr_host_log) */
    {
        const char *q = getenv("HR_COMPARE_EXIT");
        m_args.quit = q && q[0] == '1' ? quit_now : NULL;
    }
    hos_log("hr host: hr starts on its own thread (RomFS %s, store %s, cache %s, validation %s)", m_romfs, m_store, m_cache,
            m_args.validate ? "on" : "off");
    if (!os_thread_start(init_thread, NULL, 1 << 20, "hr host init")) return hos_log("hr host: no thread for hr's init"), 0;
    return 1;
}

/* (hooks.c game_frame, at each present) */
void hr_host_frame(void) {
    static int on = -1, loaded;
    const hr_host_api *spine = frame_spine_started();
    if (spine) spine->spine_frame(hos_present_count);   /* (the calls back into the game counted) */
    if (on < 0) on = setting_bool(SET_HR_HOST);
    if (!on) return;
    if (!loaded) loaded = load() ? 1 : -1;
    if (loaded > 0 && hos_present_count % 600 == 0) m_api->status(hos_present_count);
}
