/* libs' host for the C that is left (runtime/, games/oot/patches, libs/src/vk/): the PC's threads, files, clocks,
   memory, the log, the window and pads, each a call of the C++ in host/host_*.h, which says what it does. A declaration goes when its last
   caller is C++; new code takes the C++.

   Conventions:
   - timeouts are nanoseconds, OS_FOREVER (any negative value) waits without end;
   - a call that can fail for a reason the caller tells apart returns 0 or a negative OS_E* code (host::Error);
   - the locks and once words are plain structs, valid when zeroed (or set to their _INIT);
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
    OS_ENOSPC = -9,
    OS_ELOSTLINK = -10,  /* a link on the way leads to nothing */
};

/* ---- atomics: GCC/Clang builtins, sequentially consistent, on any integer or pointer width ---------------------- */
#define os_atomic_load(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define os_atomic_store(p, v) __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define os_atomic_inc(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)               /* the new value */
#define os_atomic_dec(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)               /* the new value */
#define os_atomic_add(p, v) __atomic_add_fetch((p), (v), __ATOMIC_SEQ_CST)          /* the new value */
#define os_atomic_xchg(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)        /* the old value */
/* *p = desired if *p == expected; the value *p had (== expected: it was swapped) */
#define os_atomic_cas(p, expected, desired) __sync_val_compare_and_swap((p), (expected), (desired))

/* ---- time ---------------------------------------------------------------------------------------------------------- */
int64_t os_now_ns(void);                    /* monotonic */
void os_sleep_ns(int64_t ns);               /* at least ns (to within the kernel's wake-up latency: no rounding to ms) */

/* ---- locks ----------------------------------------------------------------------------------------------------------- */
/* recursive (host::Mutex) */
typedef struct os_mutex { uint32_t words[3]; } os_mutex;
#define OS_MUTEX_INIT {{0}}
/* any number of readers or one writer; writers go first (host::ReaderWriterLock) */
typedef struct os_rwlock { uint32_t words[4]; } os_rwlock;
#define OS_RWLOCK_INIT {{0}}

void os_mutex_lock(os_mutex *m);
void os_mutex_unlock(os_mutex *m);

void os_rwlock_lock(os_rwlock *l);           /* exclusive */
void os_rwlock_unlock(os_rwlock *l);
void os_rwlock_lock_shared(os_rwlock *l);
void os_rwlock_unlock_shared(os_rwlock *l);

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
void os_thread_release(os_thread *t);
uint32_t os_tid(void);                  /* the calling thread's */
void os_thread_name(os_thread *t, char *out, size_t cap);
enum { OS_PRIO_IDLE = -3, OS_PRIO_LOWEST = -2, OS_PRIO_BELOW = -1, OS_PRIO_NORMAL = 0, OS_PRIO_ABOVE = 1, OS_PRIO_HIGHEST = 2 };
/* whether it took */
bool os_thread_set_priority(os_thread *t, int prio);
int os_thread_priority(os_thread *t);                  /* the one last set that took */
__attribute__((noreturn)) void os_exit(int code);      /* at once: stdio flushed, no exit handlers, no destructors */

/* ---- processors ------------------------------------------------------------------------------------------------------ */
int os_cpu_count(void);                      /* logical processors online */

/* ---- memory ---------------------------------------------------------------------------------------------------------- */
enum { OS_PROT_NONE = 0, OS_PROT_R = 1, OS_PROT_W = 2, OS_PROT_X = 4, OS_PROT_RW = 3, OS_PROT_RX = 5, OS_PROT_RWX = 7 };
size_t os_page_size(void);
int os_mem_protect(void *addr, size_t size, int prot);   /* (commits reserved pages, with a prot other than NONE) */
/* which pages of [addr, addr + size) are in memory (addr page-aligned): out[i] & 1 for the i-th; 0 or < 0 */
int os_mem_resident(const void *addr, size_t size, uint8_t *out);
/* the process's memory in use, in bytes: resident in all, and of it private, file-backed and shared (0 when unknown) */
typedef struct { uint64_t resident, private_bytes, file_bytes, shared_bytes; } os_mem_use;
void os_mem_use_get(os_mem_use *out);

/* ---- faults: access violations, illegal instructions, division by zero, traps ---------------------------------------- */
/* OS_FAULT_ABORT: abort() (SIGABRT on Linux), asked of the last handler only: nothing resumes it */
enum { OS_FAULT_ACCESS = 1, OS_FAULT_ILLEGAL, OS_FAULT_DIVIDE, OS_FAULT_TRAP, OS_FAULT_ABORT };
typedef struct { int kind, write; uintptr_t addr, pc; } os_fault;   /* (addr, write: for OS_FAULT_ACCESS) */
enum { OS_FAULT_PASS = 0, OS_FAULT_RESUME = 1 };   /* a handler's answer: not mine / handled, run on */
typedef int (*os_fault_fn)(const os_fault *f);
void os_fault_add(os_fault_fn fn, bool first);   /* asked in order, first ones first */
/* From a handler that resumes an access fault: the faulting instruction runs once more as a single step, then done(arg)
   is called on that thread (in the signal / exception context: async-signal-safe work only). false: no single step
   here (only Linux on x86-64) */
bool os_fault_step(void (*done)(void *arg), void *arg);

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
uintptr_t os_exe_base(void);

/* ---- files and folders ----------------------------------------------------------------------------------------------- */
typedef struct os_file os_file;
enum { OS_READ = 1, OS_WRITE = 2, OS_CREATE = 4, OS_EXCL = 8, OS_TRUNC = 16 };
os_file *os_file_open(const char *path, int flags, int *err);   /* (a folder is refused: OS_EACCES) */
int64_t os_file_read_at(os_file *f, void *buf, size_t n, uint64_t at);         /* bytes read (0: end), or < 0 */
int64_t os_file_write_at(os_file *f, const void *buf, size_t n, uint64_t at);  /* bytes written (all), or < 0 */
int64_t os_file_size(os_file *f);
int os_file_resize(os_file *f, uint64_t size);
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
int os_rename(const char *from, const char *to, bool replace);
/* the executable's path as os_exe_path's, but in the game folder when the executable is in its "bin": a caller strips the
   name and adds a file's (host::GetGamePath) */
uint32_t hos_game_path_a(char *buf, uint32_t size);

/* ---- the log (host_Log.h) -------------------------------------------------------------------------------------------- */
void hos_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void hos_log_line(const char *line);
void hos_log_flush(void);

/* ---- the window (host/media/host_Window.h) ------------------------------------------------------------------------------ */
int hos_display_refresh_mhz(void);
int hos_key_down(int vk);       /* a key (VK_*) or mouse button down in the focused window */
int hos_window_focused(void);
int hos_mouse_take(int32_t *dx, int32_t *dy);    /* the motion since the last call: 1 when captured */
void hos_mouse_give_back(int32_t dx, int32_t dy);

/* host::media::Key, for C */
#ifndef __cplusplus
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_NUMPAD0 0x60
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#endif

/* ---- the pads (host/media/host_Gamepads.h) ------------------------------------------------------------------------------ */
int hos_sdl_pads(uint64_t *buttons, int32_t stick[4]);
void hos_sdl_pad_first_name(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
