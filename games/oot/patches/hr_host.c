/* Game patch: the module with the translated frame (hrhost/, docs/graphics/hr-in-process.md), loaded at the first use of
   hr.spine (frame_spine.c). With hr.spine off (the default) nothing is loaded. */
#include <stdio.h>
#include <string.h>
#include "hos.h"
#include "hos_paths.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;   /* (display.c) */
const hr_host_api *frame_spine_started(void);   /* (frame_spine.c) NULL: the game's own frame runs */

static const hr_host_api *volatile m_api;   /* (the module's table, from its constructor at os_lib_open) */

/* (hr_host.h HR_HOST_EXE_IMPORTS: what the module calls in the executable; exported, ounce/builder link.rs) */
void hr_host_log(const char *line) { hos_log("%s", line); }
void hr_host_register(const hr_host_api *api) { __atomic_store_n(&m_api, api, __ATOMIC_RELEASE); }

/* the game folder (the executable's, hos_paths.h), with a trailing '/' */
static int game_dir(char *out, size_t cap) {
    const uint32_t n = hos_game_path_a(out, (uint32_t)cap);
    if (!n || n >= cap) return 0;
    char *slash = strrchr(out, '/');
    if (!slash) return 0;
    slash[1] = 0;
    return 1;
}
/* (once: m_api stays NULL when the module did not load) */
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
    if (!os_lib_open(lib)) {
        hos_log("hr host: %s did not load (meson compile -C build/zoo hookshot_hrhost)", lib);
        return;
    }
    const hr_host_api *api = __atomic_load_n(&m_api, __ATOMIC_ACQUIRE);
    if (!api || api->size != sizeof(hr_host_api)) {
        hos_log("hr host: %s %s", lib, api ? "is of another build (its table's size differs)" : "registered no table (hr_host_register)");
        m_api = NULL;
        return;
    }
    hos_log("hr host: loaded %s", lib);
}
const hr_host_api *hr_host_table(void) {
    static os_once once;
    os_once_run(&once, module_open, NULL);
    return m_api;
}

/* (hooks.c game_frame, at each present) the calls back into the game counted */
void hr_host_frame(void) {
    const hr_host_api *spine = frame_spine_started();
    if (spine) spine->spine_frame(hos_present_count);
}
