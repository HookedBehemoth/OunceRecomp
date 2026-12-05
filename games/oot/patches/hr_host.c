/* Game patch: the module with the translated frame (hrhost/, docs/graphics/hr-in-process.md), loaded at its first use
   (frame_spine.c). With hr.spine=0 nothing is loaded. */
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
/* (once; without a usable module the game stops here: it never runs its own frame in silence) */
static void module_open(void *arg) {
    (void)arg;
#ifdef _WIN32
    hos_fatal(NULL, "the translated frame (hr.spine) has no Windows build yet: hookshot_hrhost.dll is missing. hr.spine=0 runs the game's own frame");
#else
    char dir[OS_PATH_MAX], lib[OS_PATH_MAX];
    const char *set = setting_str(SET_HR_HOST_LIB);
    if (set && *set) snprintf(lib, sizeof lib, "%s", set);
    else {
        if (!game_dir(dir, sizeof dir)) hos_fatal(NULL, "the translated frame: the game's folder is not known");
        snprintf(lib, sizeof lib, "%shookshot_hrhost.so", dir);
        if (os_path_kind(lib) == OS_PATH_NONE)   /* (a development game folder is <checkout>/work/<game>/game) */
            snprintf(lib, sizeof lib, "%s../../../build/zoo/hrhost/hookshot_hrhost.so", dir);
        if (os_path_kind(lib) == OS_PATH_NONE)
            hos_fatal(NULL, "the translated frame: hookshot_hrhost.so is missing beside the game (%s). Build the game again (ounce build oot)", dir);
    }
    if (!os_lib_open(lib))
        hos_fatal(NULL, "the translated frame: %s could not be loaded: %s. Build the game again (ounce build oot)", lib, os_lib_error());
    const hr_host_api *api = __atomic_load_n(&m_api, __ATOMIC_ACQUIRE);
    if (!api) hos_fatal(NULL, "the translated frame: %s loaded, but handed over no functions (hr_host_register)", lib);
    if (api->size != sizeof(hr_host_api))
        hos_fatal(NULL, "the translated frame: %s is of another build than the game (its table has another size). Build the game again (ounce build oot)", lib);
    hos_log("hr host: loaded %s", lib);
#endif
}
const hr_host_api *hr_host_static_table(void);

const hr_host_api *hr_host_table(void) {
#ifdef _WIN32
    static os_once once;
    os_once_run(&once, module_open, NULL);
    return m_api;
#else
    return hr_host_static_table();
#endif
}

/* (hooks.c game_frame, at each present) the calls back into the game counted */
void hr_host_frame(void) {
    const hr_host_api *spine = frame_spine_started();
    if (spine) spine->spine_frame(hos_present_count);
}
