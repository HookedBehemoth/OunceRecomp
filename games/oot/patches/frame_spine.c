/* Game patch: the translated frame (docs/graphics/seam/frame-spine.md). With hr.spine each function below runs libs' code
   (hrhost) instead of the game's, on the game's objects and threads; the NVN calls it makes go to the renderer's functions,
   as the game's do. Off: the game's own function */
#include <string.h>
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "settings.h"
#include "../../../hrhost/hr_host.h"

uint64_t nvn_native_proc(const char *name);   /* nvn_native.c */
const hr_host_api *hr_host_table(void);       /* hr_host.c */

/* (a proc of nvn_native.c is a host function that takes its arguments in a register block: no game code is in between) */
static void call_commands(void *cmd, int32_t count, const uint64_t *handles) {
    static uint64_t proc;
    if (!__atomic_load_n(&proc, __ATOMIC_RELAXED)) __atomic_store_n(&proc, nvn_native_proc("nvnCommandBufferCallCommands"), __ATOMIC_RELAXED);
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = (uint64_t)(uintptr_t)cmd, c.x[1] = (uint32_t)count, c.x[2] = (uint64_t)(uintptr_t)handles;
    ((A64Fn)(uintptr_t)proc)(&c);
}

static const hr_host_api *m_spine;
static volatile int32_t n_layer_lists_call;
static void spine_start(void *arg) {
    (void)arg;
    static const spine_nvn procs = {call_commands};
    const hr_host_api *api = setting_int(SET_HR_SPINE) ? hr_host_table() : NULL;
    if (api) api->spine_procs(&procs);
    m_spine = api;
    hos_log("frame spine: %s", api ? "on" : "off");
}
static const hr_host_api *spine(void) {
    static os_once once;
    os_once_run(&once, spine_start, NULL);
    return m_spine;
}

PATCH_FUNC(0x807cd380, word(0x7100045f), body(0x5d617c4f7e78cafb), aapcs, none, layer_lists_call, orig, as(x0, holder), as(x1, lists), as(w2, count)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, holder, lists, count);
        return;
    }
    api->spine_layer_lists_call(GP(holder), GP(lists), (int32_t)count);
    const int32_t k = os_atomic_inc(&n_layer_lists_call);
    if (k % 1000 == 1) hos_log("frame spine: layer_lists_call: %d calls by libs", k);
}
