/* hr's module interface in the game's process (docs/graphics/hr-in-process.md): what games/oot/patches/hr_host.c, in
   the game's executable, calls in hookshot_hrhost.so, which links the renderer library (hr/). Plain C with no runtime or
   renderer/ types: the module includes nothing of the game's process, and the executable nothing of hr. The executable
   loads the module with os_lib_open and finds each function by its name. */
#ifndef HR_HOST_H
#define HR_HOST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* What the executable gives at init: the folders hr reads and writes, and its log */
typedef struct {
    uint32_t size;          /* sizeof(hr_host_args) */
    const char *romfs;      /* the game's RomFS folder (the one the game itself reads) */
    const char *store;      /* the prepared texture store (the game folder's prepared/tex) */
    const char *cache;      /* hr's cache folder: decompressed shader archives, and the translated SPIR-V under spirv/ */
    int validate;           /* the device with the validation layer */
    void (*log)(const char *line);   /* one line to the run's log, from any thread */
} hr_host_args;

/* 0: hr is up (its device, the assets over the RomFS and the store, the translation cache); else the reason is logged.
   Called once, on a thread of the executable's that does nothing else */
int hr_host_init(const hr_host_args *args);
/* hr's state (not started, initialising, up, failed) and its validation counts, as one log line */
void hr_host_status(int64_t present);

#ifdef __cplusplus
}
#endif
#endif
