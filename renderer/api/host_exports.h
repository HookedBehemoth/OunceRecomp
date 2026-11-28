/* What ounce_renderer calls in the game executable: os.h's functions and hos_mem_ledger, one row
   each as X(return type, name, (parameters), (arguments)). The one list both links read:

   - the executable exports exactly these (ounce/builder link.rs host_exports: --export-dynamic-symbol, /export);
   - Linux: the renderer leaves them undefined, and the loader binds them to the executable's exports when it maps the
     library, a needed library of the executable (renderer/meson/check_symbols.py checks that nothing else is undefined);
   - Windows: the renderer imports them from ounce_host.lib, an import library made of these rows
     (renderer/meson/host_exports_def.py), delay-loaded, the module "ounce_host.exe" mapped to the process's own
     (renderer/vk_host_windows.cpp).

   A call the renderer makes outside this list fails its link (Windows) or its symbol check (Linux): add its row here.
   Include os.h first. */
#ifndef MKWVK_HOST_EXPORTS_H
#define MKWVK_HOST_EXPORTS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The guest's memory and the host's ledger (runtime/hos_mem.c hos_mem_ledger): resident bytes by mincore, so the main memory
   line can split the process's anonymous pages into the guest's and the host's */
typedef struct hos_mem_figures {
    uint64_t ours;          /* the host ledger's sum (hos_ledger.h) */
    uint64_t handed_out;    /* address space handed to the guest: program, system region, heap, address regions */
    uint64_t pages;         /* pages AllocateMemoryPages / MapPhysicalMemory mapped (address regions, VAMM region) */
    uint64_t used_told;     /* the used memory the game is told (QueryMemoryInfo, svc GetInfo 7) */
    uint64_t total_told;    /* the total it is told */
    uint64_t res_program, res_system, res_heap, res_regions, res_vamm;   /* resident */
} hos_mem_figures;
size_t hos_mem_ledger(char *out, size_t cap, hos_mem_figures *f);   /* (runtime/hos_mem.c) */
#ifdef __cplusplus
}
#endif

#define MKWVK_HOST_EXPORTS(X)                                                                                         \
    X(int, os_cpu_count, (void), ())                                                                                  \
    X(int, os_exe_path, (char *out, size_t cap), (out, cap))                                                          \
    X(void, os_exit, (int code), (code))                                                                              \
    X(void, os_file_close, (os_file *f), (f))                                                                         \
    X(const void *, os_file_map_read, (os_file *f, size_t *size), (f, size))                                          \
    X(os_file *, os_file_open, (const char *path, int flags, int *err), (path, flags, err))                           \
    X(void, os_file_random, (os_file *f), (f))                                                                        \
    X(int64_t, os_file_read_at, (os_file *f, void *buf, size_t n, uint64_t at), (f, buf, n, at))                      \
    X(int, os_file_resize, (os_file *f, uint64_t size), (f, size))                                                    \
    X(int64_t, os_file_size, (os_file *f), (f))                                                                       \
    X(bool, os_file_trylock, (os_file *f), (f))                                                                       \
    X(int64_t, os_file_write_at, (os_file *f, const void *buf, size_t n, uint64_t at), (f, buf, n, at))               \
    X(os_lib *, os_lib_open, (const char *path), (path))                                                              \
    X(void *, os_lib_sym, (os_lib *l, const char *name), (l, name))                                                   \
    X(void, os_mem_use_get, (os_mem_use *out), (out))                                                                 \
    X(int, os_mem_resident, (const void *addr, size_t size, uint8_t *out), (addr, size, out))                          \
    X(int, os_mkdir, (const char *path), (path))                                                                      \
    X(int64_t, os_now_ns, (void), ())                                                                                 \
    X(int, os_rename, (const char *from, const char *to, bool replace), (from, to, replace))                         \
    X(os_thread *, os_thread_current, (void), ())                                                                     \
    X(void, os_thread_name, (os_thread *t, char *out, size_t cap), (t, out, cap))                                     \
    X(int, os_thread_priority, (os_thread *t), (t))                                                                   \
    X(void, os_thread_release, (os_thread *t), (t))                                                                   \
    X(bool, os_thread_set_priority, (os_thread *t, int prio), (t, prio))                                              \
    X(os_thread *, os_thread_start, (os_thread_fn fn, void *arg, size_t stack, const char *name), (fn, arg, stack, name)) \
    X(uint32_t, os_tid, (void), ())                                                                                   \
    X(size_t, hos_mem_ledger, (char *out, size_t cap, hos_mem_figures *f), (out, cap, f))
#endif
