/* The runtime's OS layer: everything it asks of the operating system, under names of its own. The host's
   C files reach the system through this header (no <pthread.h>, <sys/mman.h> or <dlfcn.h> of their own; the few
   Linux-only details, such as the guest memory's memfd, stay where they are used); its implementation is os_linux.c,
   which depends on nothing of the runtime's.

   Conventions:
   - timeouts are nanoseconds, OS_FOREVER (any negative value) waits without end;
   - a call that can fail for a reason the caller tells apart returns 0 or a negative OS_E* code;
   - the locks, condition variables, events and once words are plain structs, valid when zeroed (or set to their
     _INIT), never allocated by this layer. They are futex words: a wake makes a system call only when a thread sleeps
     on the word (each counts its sleepers), and an uncontended lock or unlock is one atomic instruction;
   - paths are UTF-8, with '/' as the separator. */
#ifndef OUNCE_OS_H
#define OUNCE_OS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define OS_PATH_MAX 4096
#define OS_FOREVER ((int64_t)-1)

enum {
    OS_OK = 0,
    OS_EFAIL = -1,       /* (anything not below) */
    OS_ENOENT = -2,      /* no such file or folder (or a part of the path is missing) */
    OS_EEXIST = -3,      /* it exists already */
    OS_EACCES = -4,      /* not allowed (or a folder where a file was asked for) */
    OS_ENOMEM = -5,
    OS_ETIMEDOUT = -6,
    OS_ENOTEMPTY = -7,   /* a folder still holding something */
    OS_EINVAL = -8,
};

/* ---- atomics: GCC/Clang builtins, sequentially consistent, on any integer or pointer width ---------------------- */
#define os_atomic_load(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define os_atomic_store(p, v) __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define os_atomic_inc(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)               /* the new value */
#define os_atomic_dec(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)               /* the new value */
#define os_atomic_add(p, v) __atomic_add_fetch((p), (v), __ATOMIC_SEQ_CST)          /* the new value */
#define os_atomic_fetch_add(p, v) __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)    /* the old value */
#define os_atomic_fetch_or(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)      /* the old value */
#define os_atomic_fetch_and(p, v) __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)    /* the old value */
#define os_atomic_xchg(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)        /* the old value */
/* *p = desired if *p == expected; the value *p had (== expected: it was swapped) */
#define os_atomic_cas(p, expected, desired) __sync_val_compare_and_swap((p), (expected), (desired))

/* ---- time ---------------------------------------------------------------------------------------------------------- */
int64_t os_now_ns(void);                    /* monotonic */
void os_sleep_ns(int64_t ns);               /* at least ns (to within the kernel's wake-up latency: no rounding to ms) */
void os_yield(void);                        /* gives the core to another ready thread, if there is one */

/* ---- locks ----------------------------------------------------------------------------------------------------------- */
#ifdef _WIN32
/* a mutex: not recursive, owner unchecked. state 0 free, 1 held, 2 held with (possible) sleepers */
typedef struct os_mutex { volatile uint32_t state; } os_mutex;
#define OS_MUTEX_INIT {0}

/* a reader/writer lock: any number of readers or one writer. Writers go first: a new reader waits while a writer holds
   the lock or waits for it */
typedef struct os_rwlock { volatile uint32_t state; } os_rwlock;
#define OS_RWLOCK_INIT {0}

/* a condition variable, with an os_mutex held. Wake-ups may be spurious: wait in a loop
   on the condition. A signal or broadcast with no thread waiting is a load and nothing else. */
typedef struct os_cond { volatile uint32_t seq, waiters; } os_cond;
#define OS_COND_INIT {0, 0}

/* an event: set or not. An auto-reset event lets one waiter through per set (the wait takes it); a manual one stays set
   until reset and lets every waiter through */
typedef struct os_event { volatile uint32_t state, waiters; uint32_t manual; } os_event;
#define OS_EVENT_INIT(manual) {0, 0, (manual)}   /* (not set) */
#else
#ifdef __cplusplus
#define OS_ALIGN(n) alignas(n)
#else
#define OS_ALIGN(n) _Alignas(n)
#endif
typedef struct os_mutex { OS_ALIGN(8) uint8_t storage[0x20]; } os_mutex;
#define OS_MUTEX_INIT {{0}}

typedef struct os_rwlock { OS_ALIGN(8) uint8_t storage[0x30]; } os_rwlock;
#define OS_RWLOCK_INIT {{0}}

typedef struct os_cond { OS_ALIGN(4) uint8_t storage[0x08]; } os_cond;
#define OS_COND_INIT {{0}}

typedef struct os_event { OS_ALIGN(4) uint8_t storage[0x28]; } os_event;
#define OS_EVENT_INIT(manual) {{0, 0, 0, 0, (manual) ? 0 : 1, 0, 0, 0}}
#undef OS_ALIGN
#endif

void os_mutex_lock(os_mutex *m);
void os_mutex_unlock(os_mutex *m);

void os_rwlock_lock(os_rwlock *l);           /* exclusive */
void os_rwlock_unlock(os_rwlock *l);
void os_rwlock_lock_shared(os_rwlock *l);
void os_rwlock_unlock_shared(os_rwlock *l);

int os_cond_wait(os_cond *c, os_mutex *m, int64_t timeout_ns);       /* 0 or OS_ETIMEDOUT; m held again on return */
void os_cond_signal(os_cond *c);
void os_cond_broadcast(os_cond *c);

void os_event_init(os_event *e, bool manual, bool set);
void os_event_set(os_event *e);
int os_event_wait(os_event *e, int64_t timeout_ns);   /* 0 (set; auto-reset: taken) or OS_ETIMEDOUT */

/* a one-time start-up: the first caller runs fn(arg), every other waits until it has returned (asleep, not spinning) */
typedef struct os_once { volatile uint32_t state; } os_once;
#define OS_ONCE_INIT {0}
void os_once_run(os_once *o, void (*fn)(void *arg), void *arg);
#define os_once_done(o) (os_atomic_load(&(o)->state) == 3)   /* (fn has returned) */

/* ---- threads --------------------------------------------------------------------------------------------------------- */
typedef struct os_thread os_thread;
typedef void (*os_thread_fn)(void *arg);
/* a new thread running fn(arg), with a stack of that size (0: 8 MB) and that name: its handle, NULL when it could not
   be made. The handle stays valid until os_thread_release, also after the thread ends. */
os_thread *os_thread_start(os_thread_fn fn, void *arg, size_t stack, const char *name);
os_thread *os_thread_current(void);   /* the calling thread's (any thread's, also one this layer did not start) */
void os_thread_retain(os_thread *t);   /* one more reference (os_thread_current's handle is borrowed: retain to keep it) */
void os_thread_release(os_thread *t);
int os_thread_join(os_thread *t, int64_t timeout_ns);   /* 0 (it has ended) or OS_ETIMEDOUT */
uint32_t os_thread_tid(os_thread *t);   /* the system's thread id */
uint32_t os_tid(void);                  /* the calling thread's */
int64_t os_self_cpu_ns(void);          /* the CPU time the calling thread has used, in ns */
void os_thread_set_name(os_thread *t, const char *name);
void os_thread_name(os_thread *t, char *out, size_t cap);
enum { OS_PRIO_IDLE = -3, OS_PRIO_LOWEST = -2, OS_PRIO_BELOW = -1, OS_PRIO_NORMAL = 0, OS_PRIO_ABOVE = 1, OS_PRIO_HIGHEST = 2 };
/* whether it took (Linux: nice values; raising one back needs the system's leave, and fails without it) */
bool os_thread_set_priority(os_thread *t, int prio);
int os_thread_priority(os_thread *t);                  /* the one last set that took */
uint64_t os_thread_set_affinity(os_thread *t, uint64_t mask);   /* the mask it had; 0 when refused */
__attribute__((noreturn)) void os_thread_exit(void);
__attribute__((noreturn)) void os_exit(int code);      /* at once: stdio flushed, no exit handlers, no destructors */
/* every thread of the process (also those this layer did not start), each once: fn(ctx, its system id, its name, the
   CPU time it has used in ns). The count */
typedef void (*os_threads_cpu_fn)(void *ctx, uint32_t tid, const char *name, int64_t cpu_ns);
int os_threads_cpu(os_threads_cpu_fn fn, void *ctx);

/* ---- processors ------------------------------------------------------------------------------------------------------ */
int os_cpu_count(void);                      /* logical processors online */
uint64_t os_process_affinity(void);          /* the processors the process may use (as it started), one bit each */
int os_cpu_cores(uint64_t *masks, int cap);  /* one mask per physical core (its SMT siblings): how many cores */

/* ---- fibers: contexts switched by hand, each on a stack of its own --------------------------------------------------- */
typedef struct os_fiber os_fiber;
typedef void (*os_fiber_fn)(void *arg);   /* (returning from it ends the thread) */
os_fiber *os_fiber_from_thread(void);     /* the calling thread's own context, as a fiber to switch back to */
os_fiber *os_fiber_create(size_t stack, os_fiber_fn fn, void *arg);
void os_fiber_switch(os_fiber *to);
void os_fiber_delete(os_fiber *f);        /* (the running fiber: ends the thread) */

/* ---- memory ---------------------------------------------------------------------------------------------------------- */
enum { OS_PROT_NONE = 0, OS_PROT_R = 1, OS_PROT_W = 2, OS_PROT_X = 4, OS_PROT_RW = 3, OS_PROT_RX = 5, OS_PROT_RWX = 7 };
size_t os_page_size(void);
int os_mem_protect(void *addr, size_t size, int prot);   /* (commits reserved pages, with a prot other than NONE) */
/* which pages of [addr, addr + size) are in memory (addr page-aligned): out[i] & 1 for the i-th; 0 or < 0 */
int os_mem_resident(const void *addr, size_t size, uint8_t *out);
/* the process's memory in use, in bytes: resident in all, and of it private, file-backed and shared (0 when unknown) */
typedef struct { uint64_t resident, private_bytes, file_bytes, shared_bytes; } os_mem_use;
void os_mem_use_get(os_mem_use *out);
/* the machine's memory and swap, in bytes (installed, not free): 0 or < 0 */
int os_mem_available(uint64_t *ram, uint64_t *swap);

/* ---- faults: access violations, illegal instructions, division by zero, traps ---------------------------------------- */
/* OS_FAULT_ABORT: abort() (SIGABRT on Linux), asked of the last handler only: nothing resumes it */
enum { OS_FAULT_ACCESS = 1, OS_FAULT_ILLEGAL, OS_FAULT_DIVIDE, OS_FAULT_TRAP, OS_FAULT_ABORT };
typedef struct { int kind, write; uintptr_t addr, pc; } os_fault;   /* (addr, write: for OS_FAULT_ACCESS) */
enum { OS_FAULT_PASS = 0, OS_FAULT_RESUME = 1 };   /* a handler's answer: not mine / handled, run on */
typedef int (*os_fault_fn)(const os_fault *f);
void os_fault_add(os_fault_fn fn, bool first);   /* asked in order, first ones first */
void os_fault_set_last(os_fault_fn fn);          /* asked when no handler resumed (a crash report) */
/* From a handler that resumes an access fault: the faulting instruction runs once more as a single step, then done(arg)
   is called on that thread (in the signal / exception context: async-signal-safe work only). false: no single step
   here (only Linux on x86-64) */
bool os_fault_step(void (*done)(void *arg), void *arg);
#if defined(__linux__)
/* (os_guest_linux.c's mprotect dirty-page watch only) fault: asked before every os_fault_add handler; kernel_write:
   called with a caller's buffer before the kernel writes into it (os_file_read_at; again after an EFAULT), since a
   kernel write into a write-protected page fails with EFAULT instead of faulting. Either may be NULL. */
void os_fault_set_watch(os_fault_fn fault, void (*kernel_write)(void *p, size_t n));
#endif

/* ---- modules --------------------------------------------------------------------------------------------------------- */
typedef struct os_lib os_lib;
/* a library's file name on this system: OS_LIB("libvulkan.so.1", "vulkan-1.dll") */
#ifdef _WIN32
#define OS_LIB(linux_name, windows_name) windows_name
#else
#define OS_LIB(linux_name, windows_name) linux_name
#endif
os_lib *os_lib_open(const char *path);   /* a shared library (by path, or a bare name the loader searches); NULL */
void *os_lib_sym(os_lib *l, const char *name);
int os_exe_path(char *out, size_t cap);  /* the executable's full path: its length, 0 on failure */
/* the base address of the module holding addr (0: none), and its path into out when given */
uintptr_t os_module_of(const void *addr, char *out, size_t cap);
uintptr_t os_exe_base(void);
/* the calling thread's return addresses, innermost first, at most cap: how many */
int os_backtrace(void **pcs, int cap);

/* ---- files and folders ----------------------------------------------------------------------------------------------- */
typedef struct os_file os_file;
enum { OS_READ = 1, OS_WRITE = 2, OS_CREATE = 4, OS_EXCL = 8, OS_TRUNC = 16 };
os_file *os_file_open(const char *path, int flags, int *err);   /* (a folder is refused: OS_EACCES) */
int64_t os_file_read_at(os_file *f, void *buf, size_t n, uint64_t at);         /* bytes read (0: end), or < 0 */
int64_t os_file_write_at(os_file *f, const void *buf, size_t n, uint64_t at);  /* bytes written (all), or < 0 */
int64_t os_file_size(os_file *f);
int os_file_resize(os_file *f, uint64_t size);
int os_file_flush(os_file *f);
void os_file_close(os_file *f);
/* an exclusive lock on the file, without waiting: false when another process holds one. Held until the file closes. */
bool os_file_trylock(os_file *f);
/* the whole file mapped read-only (its size into *size): NULL when empty or on failure. Kept for the process's life;
   it outlives the file's closing. */
const void *os_file_map_read(os_file *f, size_t *size);
/* reads of the file will be scattered: no read-ahead (a scan of record headers through a large file reads those alone) */
void os_file_random(os_file *f);
enum { OS_PATH_NONE = 0, OS_PATH_FILE = 1, OS_PATH_DIR = 2, OS_PATH_LINK = 4 };   /* (LINK: added to FILE or DIR) */
int os_path_kind(const char *path);   /* what is there (links followed; OS_PATH_LINK when the path itself is one) */
int os_mkdir(const char *path);       /* 0, OS_EEXIST, OS_ENOENT (the parent is missing), ... */
int os_rmdir(const char *path);
int os_remove(const char *path);
int os_rename(const char *from, const char *to, bool replace);
int os_chdir(const char *path);
typedef struct os_dir os_dir;
typedef struct { char name[256]; int kind; uint64_t size; } os_dirent;   /* (kind: as os_path_kind's) */
os_dir *os_dir_open(const char *path, int *err);
bool os_dir_next(os_dir *d, os_dirent *e);   /* the next entry, "." and ".." left out; false at the end */
void os_dir_close(os_dir *d);
bool os_stderr_shown(void);   /* stderr goes somewhere a person sees (a terminal, a file or a pipe; not /dev/null) */
/* the process's arguments as UTF-8 (main's argv, on Linux; Windows: its UTF-16 command line, and the C library's
   narrow file calls (fopen) set to take UTF-8 too): call first in main */
char **os_args(int *argc, char **argv);
/* the process without address randomization (Linux: personality ADDR_NO_RANDOMIZE, as setarch -R; the process executes
   itself again with argv once, before any thread starts, and returns there with it set); 1 when it runs so (Windows: 0) */
int os_no_aslr(char **argv);
/* the user's own data folder for programs (Linux: $XDG_DATA_HOME, else ~/.local/share; Windows: %LOCALAPPDATA%),
   made if missing: its length, 0 when there is none */
int os_data_home(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
