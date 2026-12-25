/* Horizon OS layer, native host: process start and boot.

   What rtld and nn::init::Start do on hardware, done here:
   map the guest window, load the relocated image (nx_image.py already linked it), make this host thread the
   guest main thread, run every module's DT_INIT in rtld's order (the SDK crt's _init: TLS registration with musl,
   then the module's constructors), then nninitStartup and nnMain.

   Usage: <the game's exe> [image.bin] [--romfs <dir>] [--user <dir>] [--options <file>] [--set <key>=<value>]...
   (the settings: libs/include/ounce/ounce_Settings.h) */
#include "hos.h"
#include "game_hooks.h"
#include "vk_api.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef OUNCE_VERSION   /* (ounce/builder gives it: the release and a fingerprint of the sources, ounce/builder/src/version.rs) */
#define OUNCE_VERSION "unknown"
#endif
const char *hos_version(void) { return OUNCE_VERSION; }
#include "os.h"

static int no_aslr;   /* (mem.fixed: the process runs without address randomization: main) */
/* (linux) the separator of the paths the executable's folder is joined with */

#define IMAGE_BASE hos_image_base   /* (the lift's: original guest base) */

/* gen/hos_image.ll */
extern const uint64_t hos_main_stack_size;
extern const int hos_main_priority, hos_main_core, hos_module_count;
extern const A64Fn hos_module_init[];
extern const char *const hos_module_name[];
extern const A64Fn hos_entry_nninitStartup, hos_entry_nnMain;
extern const A64Fn hos_entry_init_libc0, hos_entry_init_libc1, hos_entry_init_libc2, hos_entry_nnosInitialize,
    hos_entry_nninitInitializeSdkModule;
/* nn::fs */
extern const char *hos_romfs_dir, *hos_user_dir;

int hos_large_pages;

/* Call the guest function f (an entry of gen/hos_image.ll) as a fresh call from the top of the main thread's stack,
   with whatever arguments the caller put in x0-x7 (call_guest clears x0 and x1 first; call_guest_args keeps them). */
static void call_guest_args(Ctx *c, A64Fn f, uint64_t sp, const char *what) {
    if (!f) hos_fatal(c, "%s: the image has no such function", what);
    hos_log("boot: %s (%#llx)", what, (unsigned long long)a64_guest_of((uint64_t)(uintptr_t)f));
    c->x[30] = 0;
    c->x[31] = sp;
    f(c);
}
static void call_guest(Ctx *c, A64Fn f, uint64_t sp, const char *what) {
    c->x[0] = c->x[1] = 0;
    call_guest_args(c, f, sp, what);
}

/* A folder tree copied and deleted: the input record's copy of the saves (main) */
static int is_dir(const char *p) {
    return (os_path_kind(p) & OS_PATH_DIR) != 0;
}
static int copy_tree(const char *from, const char *to) {
    if (!is_dir(from)) {
        FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
        int ok = in && out;
        char buf[1 << 16];
        for (size_t n; ok && (n = fread(buf, 1, sizeof buf, in)) > 0;) ok = fwrite(buf, 1, n, out) == n;
        ok = ok && in && !ferror(in);
        if (in) fclose(in);
        if (out && fclose(out)) ok = 0;
        return ok;
    }
    if (os_mkdir(to) && !is_dir(to)) return 0;
    os_dir *d = os_dir_open(from, NULL);
    os_dirent e;
    int ok = 1;
    while (d && ok && os_dir_next(d, &e)) {
        char a[OS_PATH_MAX], b[OS_PATH_MAX];
        snprintf(a, sizeof a, "%s/%s", from, e.name);
        snprintf(b, sizeof b, "%s/%s", to, e.name);
        ok = copy_tree(a, b);
    }
    os_dir_close(d);
    return ok;
}
static void delete_tree(const char *p) {
    if (!is_dir(p)) {
        os_remove(p);
        return;
    }
    os_dir *d = os_dir_open(p, NULL);
    os_dirent e;
    while (d && os_dir_next(d, &e)) {
        char a[OS_PATH_MAX];
        snprintf(a, sizeof a, "%s/%s", p, e.name);
        delete_tree(a);
    }
    os_dir_close(d);
    os_rmdir(p);
}
/* The folders of the save folder the game reads (nn::fs's mounts: save/, temp/ and cache/), copied to `to` afresh. Only
   these: the save folder is the data folder in a window run, which also holds the recordings themselves (<game>/rec/), the
   golden runs and the pictures, and a whole copy nested each recording inside itself */
static int copy_saves(const char *from, const char *to) {
    static const char *const parts[] = {"save", "temp", "cache"};
    delete_tree(to);
    if (os_mkdir(to) && !is_dir(to)) return 0;
    int ok = 1;
    for (unsigned i = 0; i < sizeof parts / sizeof *parts; i++) {
        char a[OS_PATH_MAX], b[OS_PATH_MAX];
        snprintf(a, sizeof a, "%s/%s", from, parts[i]);
        snprintf(b, sizeof b, "%s/%s", to, parts[i]);
        if (is_dir(a)) ok &= copy_tree(a, b);
    }
    return ok;
}
/* Saves live in the game folder's user/ when it has one (the builder makes it), so the folder holds the whole
   game, one that can be written; else in the data folder's ounce/ (os_data_home: ~/.local/share/ounce, %LOCALAPPDATA%\ounce). --user still
   wins. Either folder holds every title's saves apart, in save/<program id>/ (nn::fs). */
static const char *saves_dir(const char *beside) {
    static char dir[OS_PATH_MAX];
    char home[OS_PATH_MAX];
    if (os_data_home(home, sizeof home)) snprintf(dir, sizeof dir, "%s/ounce", home);
    else dir[0] = 0;
    int hos_folder_takes_files(const char *folder);   /* (libs/src/fs/fs_Mount.cpp) */
    const int beside_is_there = is_dir(beside);
    char old[OS_PATH_MAX + 32], mine[OS_PATH_MAX + 32];
    snprintf(old, sizeof old, "%s/save/%016llx", dir, (unsigned long long)hos_program_id);
    snprintf(mine, sizeof mine, "%s/save/%016llx", beside, (unsigned long long)hos_program_id);
    /* (with saves of the game in it, it stays the one, and nn::fs ends the program: elsewhere the game would find none) */
    if (beside_is_there && !is_dir(mine) && !hos_folder_takes_files(beside)) {
        hos_log("saves: %s cannot be written: the saves are in %s", beside, dir[0] ? dir : "no other place either");
    } else if (beside_is_there) {
        if (dir[0] && is_dir(old) && !is_dir(mine)) hos_log("saves: in %s; an earlier build's are in %s (copy them over to continue them)", beside, dir);
        return beside;
    }
    if (!dir[0]) return beside;
    os_mkdir(dir);
    return os_path_kind(dir) == OS_PATH_NONE ? beside : dir;
}

float hos_aspect_ratio = 0;   /* (the window's default shape: runtime/display.c) */
/* (games/oot/patches/oot_probes.c, the widescreen rows) read by the widescreen patches in the game's code; 0: the game's own 16:9 */
volatile uint64_t hos_wide_out, hos_wide_scene;
/* (games/oot/patches/oot_probes.c) mode 1's scene base scale 1.0 instead of 0.8 (scene_native) */
volatile int hos_native_scene;
volatile float hos_wide_ratio, hos_wide_squeeze, hos_wide_margin;
/* (runtime, issue 1241) The game needs about 10 GB of memory and swap together (the page file on Windows): on 8 GB of RAM
   and no swap it closed before the title with no word of why, and adding swap let it play. Below that, the log says so and
   a message says it once at boot; the game starts anyway. The text, or 0 when there is enough */
#define HOS_MEMORY_NEEDED_MB 10240ull
static int memory_notice_text(unsigned long long ram_mb, unsigned long long swap_mb, char *out, size_t cap) {
    if (ram_mb + swap_mb >= HOS_MEMORY_NEEDED_MB) return 0;
    snprintf(out, cap,
             "This PC has %.1f GB of memory and %.1f GB of swap (the page file on Windows). The game needs about %llu GB of the "
             "two together; with less it can close by itself while it loads.\n\nClose other programs, or add swap (on Windows: "
             "let it manage the page file's size), then start the game again. It starts now anyway.",
             ram_mb / 1024.0, swap_mb / 1024.0, HOS_MEMORY_NEEDED_MB / 1024);
    return 1;
}
#ifndef A64_MEM_ZERO
static void memory_notice(void) {
    uint64_t ram_b, swap_b;
    if (os_mem_available(&ram_b, &swap_b)) return;
    const unsigned long long ram = ram_b >> 20, swap = swap_b >> 20;   /* (MB) */
    char text[512];
    if (!memory_notice_text(ram, swap, text, sizeof text)) {
        hos_log("boot: %llu MB of memory, %llu MB of swap", ram, swap);
        return;
    }
    hos_log("boot: LOW MEMORY: %llu MB of memory, %llu MB of swap, below the ~%llu MB the game needs", ram, swap, HOS_MEMORY_NEEDED_MB);
    if (setting_bool(SET_HEADLESS)) return;
    hos_sdl_message_box("OunceRecomp", text);
}
#endif
static int game_main(int argc, char **argv) {
    {   // (started from its icon the game has nowhere to log to: ounce_log.txt beside it, last run only, for players to send in)
        if (!os_stderr_shown()) {
            char path[OS_PATH_MAX + 32];
            uint32_t n = hos_game_path_a(path, OS_PATH_MAX);
            while (n && path[n - 1] != '/') n--;
            /* (the four runs before stay as ounce_log.1.txt (the last) to .4.txt: a player who started the game again after a
               crash sent in the new run's log, and the crash was gone) */
            char from[OS_PATH_MAX + 32], to[OS_PATH_MAX + 32];
            for (int k = 4; k >= 1; k--) {
                if (k == 1) memcpy(from + n, "ounce_log.txt", 17), memcpy(from, path, n);
                else memcpy(from, path, n), snprintf(from + n, 32, "ounce_log.%d.txt", k - 1);
                memcpy(to, path, n), snprintf(to + n, 32, "ounce_log.%d.txt", k);
                os_rename(from, to, true);
            }
            memcpy(path + n, "ounce_log.txt", 17);
            if (freopen(path, "w", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
        }
    }
    hos_log("runtime %s", OUNCE_VERSION);   /* (the log's first line: which build a report comes from) */
    settings_report();
    const char *image = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--romfs") && i + 1 < argc) hos_romfs_dir = argv[++i];
        else if (!strcmp(argv[i], "--user") && i + 1 < argc) hos_user_dir = argv[++i];
        else if (!image) image = argv[i];
    }
    static char beside_image[OS_PATH_MAX], beside_romfs[OS_PATH_MAX], beside_user[OS_PATH_MAX];
    if (!image) {   /* (runtime) started with nothing, as a game is: everything beside the executable (the builder's folder) */
        char dir[OS_PATH_MAX];
        const uint32_t len = hos_game_path_a(dir, OS_PATH_MAX);
        char *slash = len ? strrchr(dir, '/') : NULL;
        if (slash) {
            *slash = 0;
            os_chdir(dir);
            snprintf(beside_image, OS_PATH_MAX, "%s/image.bin", dir);
            snprintf(beside_romfs, OS_PATH_MAX, "%s/romfs", dir);
            snprintf(beside_user, OS_PATH_MAX, "%s/user", dir);
            if (os_path_kind(beside_image) != OS_PATH_NONE) {
                image = beside_image;
                if (!hos_romfs_dir) hos_romfs_dir = beside_romfs;
                if (!hos_user_dir) hos_user_dir = saves_dir(beside_user);
            }
        }
    }
    if (!image) {
        fprintf(stderr, "usage: %s [image.bin] [--romfs <dir>] [--user <dir>] [--options <file>] [--set <key>=<value>]... [--list-settings] | --precompile\n",
                argv[0]);
        return 2;
    }
    hos_trace = setting_bool(SET_TRACE);
    if (!hos_user_dir) hos_user_dir = "user";
    os_mkdir(hos_user_dir);
    {   /* input.record=<dir>: the save folder as the game starts with it, to <dir>/user (a replay starts from it;
           ounce_InputRecording.cpp writes <dir>/input.rec) */
        const char *rec = setting_str(SET_INPUT_RECORD);
        if (rec && *rec) {
            char dir[OS_PATH_MAX], user[OS_PATH_MAX];
            snprintf(dir, sizeof dir, "%s", rec);
            for (char *p = dir + 1; *p; p++)   /* (each folder of the path) */
                if (*p == '/') { *p = 0; os_mkdir(dir); *p = '/'; }
            os_mkdir(dir);
            snprintf(user, sizeof user, "%s/user", dir);
            hos_log("hid: input record: save folder %s %s %s", hos_user_dir,
                    copy_saves(hos_user_dir, user) ? "copied to" : "NOT fully copied to", user);
        }
    }
    hos_crash_install();
    hos_stats_start();
    FILE *f = fopen(image, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", image);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    const long long file_size = ftello(f);
    fseek(f, 0, SEEK_SET);
    const uint64_t expected_size = hos_image_end - IMAGE_BASE;
    size_t n = file_size > 0 && (uint64_t)file_size == expected_size
                   ? fread(hos_image_mem, 1, (size_t)file_size, f) : 0;
    fclose(f);
    if (IMAGE_BASE + n != hos_image_end) {
        fprintf(stderr, "%s: %lld bytes (read %zu), the lifted code expects %#llx: lift and image do not match\n",
                image, file_size, n, (unsigned long long)expected_size);
        return 1;
    }
    hos_mem_init(hos_image_end);
    hos_relocate_image();
    {   /* (runtime) The game's frame follows the window (games/oot/patches/oot_probes.c's rows): its pixels are the window's (at most
           3840 x 2160's count, the shape kept) and the main camera, HUD and movies take its shape; a resize, once settled,
           sizes the frame again (libs/src/host/media/host_Window.cpp). The game draws its frame into a corner of its picture (the window
           textures), so the picture is made once as large as any frame: the screen's size (below). With
           an aspect setting or an explicit Output resolution (output_res) the frame is the game's instead:
           its picture takes that shape (or the window's) at the output's height, and a resize letterboxes it.
           Wider than 16:9 the HUD, menus and movies keep the middle 16:9; narrower they fill the frame's width. */
        const int e = setting_float(SET_ASPECT) > 0;
        int ww = 0, wh = 0, dw = 0, dh = 0;
        hos_screen_size(&dw, &dh);   /* (0 x 0 headless) */
        if (!dw && sscanf(setting_str(SET_SCREEN_SIZE), "%dx%d", &dw, &dh) != 2) dw = dh = 0;   /* (a window session's, headless) */
        if (sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &ww, &wh) == 2 && ww >= 64 && wh >= 64) {
        } else if (dh > 0) {
            wh = 720, ww = (int)(720.0 * dw / dh + 0.5);   /* (the window host_Window.cpp opens) */
        } else {
            ww = 1920, wh = 1080;   /* (the headless image's) */
        }
        extern int hos_boot_window_w, hos_boot_window_h;   /* (ounce_InputRecording.cpp: an input recording's window_size) */
        hos_boot_window_w = ww, hos_boot_window_h = wh;
        float want = e ? (float)setting_float(SET_ASPECT) : (float)ww / (float)wh;
        hos_native_scene = setting_bool(SET_SCENE_NATIVE);
        if (hos_native_scene) hos_log("boot: scene_native: the scene's base scale 1.0 (the game's 0.8 otherwise)");
        extern volatile uint64_t hos_wide_out, hos_wide_scene;
        extern volatile float hos_wide_ratio, hos_wide_squeeze, hos_wide_margin;
        int hos_output_res_set(void);   /* (runtime/nn_applet.c: an Output resolution was chosen) */
        const double game = 16.0 / 9.0;
        if (!e && !hos_output_res_set()) {
            /* (the picture holds the largest frame: the screen's (the window fullscreen), or the window's when larger or
               headless, at least 1920 x 1080, and at most 3840 x 2160's pixels, the shape kept, as the frame is
               (game_frame_size). It was at least 3840 x 2160: three 33 MB window textures and a render-target pool
               scaled for 4K (687 MB, the transient pool twice that) for a 1280 x 720 window on a 1440p screen. A frame
               larger than the picture (the window moved to a larger second screen) is held to it) */
            unsigned pw = (unsigned)(dw > ww ? dw : ww), ph = (unsigned)(dh > wh ? dh : wh);
            if (pw < 1920) pw = 1920;
            if (ph < 1080) ph = 1080;
            if ((double)pw * ph > 3840.0 * 2160.0) {
                const double r = (double)pw / ph;
                ph = (unsigned)(sqrt(3840.0 * 2160.0 / r) / 8) * 8, pw = (unsigned)(ph * r / 8) * 8;
            }
            hos_wide_out = (uint64_t)ph << 32 | pw;
            hos_wide_scene = (uint64_t)(ph * 3 / 4) << 32 | (pw * 3 / 4);
            hos_aspect_ratio = want;
            game_frame_size((uint32_t)ww, (uint32_t)wh, 1);
            hos_log("boot: the frame follows the window: picture %ux%u", pw, ph);
        } else if (want > game * 1.01 || (want > 1.0f && want < game * 0.99)) {
            /* (a screen narrower than 16:9 too, 16:10 to 5:4: the picture keeps the game's height and is narrower, the
               camera takes its ratio, and the HUD fills its width instead of a middle 16:9 wider than the screen. A 4:3
               CRT at the 1440 output: picture 1920 x 1440, scene 1440 x 1080, HUD 100%) */
            double r = want > 32.0 / 9.0 ? 32.0 / 9.0 : want < 5.0 / 4.0 ? 5.0 / 4.0 : want;
            uint32_t hos_output_size(int height);   /* (runtime/nn_applet.c: the Output resolution's height, 1440 as shipped) */
            unsigned oh = hos_output_size(1), ow = (unsigned)(oh * r / 8 + 0.5) * 8;   /* (whole multiples of 8 pixels) */
            /* (at most 3840 x 2160's pixels, the shape kept: the game's render targets come from a pool sized for its picture
               (runtime/nn_applet.c hos_rt_pool_size), and a 32:9 screen at the 4K output made a 7680 x 2160 one. Its pool at the
               output's size ran out as Kokiri Forest loaded (a null pointer, issue 1031); a pool for the whole picture, 1.4 GB,
               failed the game's own reservation at boot. 5400 x 1520 there, more than the 5120 x 1440 screens it was seen on) */
            if ((double)ow * oh > 3840.0 * 2160.0) {
                oh = (unsigned)(sqrt(3840.0 * 2160.0 / r) / 8) * 8;
                ow = (unsigned)(oh * r / 8) * 8;
            }
            const unsigned sh = oh * 3 / 4, sw = (unsigned)(ow * 0.75 / 8 + 0.5) * 8;   /* (the scene, 3/4 of the picture as shipped) */
            hos_wide_out = (uint64_t)oh << 32 | ow;
            hos_wide_scene = (uint64_t)sh << 32 | sw;
            hos_wide_ratio = (float)ow / (float)oh;
            hos_wide_squeeze = (float)fmin(1.0, game / ((double)ow / oh));   /* (a narrower screen: the whole width) */
            hos_wide_margin = (1.0f - hos_wide_squeeze) / 2.0f;
            hos_aspect_ratio = hos_wide_ratio;
            hos_log("boot: widescreen: picture %ux%u, scene %ux%u, camera ratio %.4f, HUD and movies in the middle %.1f%%", ow, oh, sw, sh,
                    (double)hos_wide_ratio, hos_wide_squeeze * 100.0);
        } else if (want > 1.0f) {
            hos_log("boot: widescreen: a %.4f screen is 16:9: the game's own picture", (double)want);
        }
    }
    hos_mem_add_total(game_memory_extra());   /* (game_hooks.h) */
    hos_log("boot: image %zu MB at %p (orig %#llx), %llu MB of memory for the game", n >> 20, (void *)hos_image_mem,
            (unsigned long long)IMAGE_BASE, (unsigned long long)(hos_mem_total() >> 20));
    if (setting_bool(SET_FIXED_ADDRESSES)) {
        uint64_t heap, heap_size;
        hos_heap_range(&heap, &heap_size);
        hos_log("boot: mem.fixed: the guest's memory at fixed addresses (heap %#llx), the process %s", (unsigned long long)heap,
                no_aslr ? "without address randomization" : "randomized (the system refused to turn it off)");
    }
#ifndef A64_MEM_ZERO
    memory_notice();
#endif
    void hos_mods_init(const char *image_path);
    hos_mods_init(image);   /* mods.c: <exe folder>\mods (RomFS files) */

    Ctx *c = hos_boot_main_thread(hos_main_stack_size);
    uint64_t sp = c->x[31];
    hos_display_start();  /* the back end started, in the game's window or (headless) without one, before any guest code */
    game_boot();          /* (game_hooks.h) */
    /* nn::init::Start's order (sdk+0xfa060), with rtld's three callbacks done here: f1 only marks rtld initialized,
       f2 is every module's DT_INIT, f3 the DT_FINIs (not needed: we never return from nnMain to unload). */
    call_guest(c, hos_entry_init_libc0, sp, "_init_libc0");
    c->x[0] = hos_thread_handle(hos_self());   /* the main thread's handle */
    c->x[1] = 0;                               /* program arguments: none (an unmapped address) */
    call_guest_args(c, hos_entry_nnosInitialize, sp, "nnosInitialize");
    hos_thread_adopt_guest(hos_self());
    call_guest(c, hos_entry_init_libc1, sp, "_init_libc1");
    /* nninitInitializeSdkModule (sdk+0xfa000) only opens the SDK's service clients (sm:, diag, oe, aoc, err, fs,
       pctl) over IPC; the HLE stands in for every one of them, so it is not run. */
    call_guest(c, hos_entry_nninitStartup, sp, "nninitStartup");
    call_guest(c, hos_entry_init_libc2, sp, "_init_libc2");
    for (int i = 0; i < hos_module_count; i++) {
        char what[64];
        snprintf(what, sizeof what, "%s DT_INIT", hos_module_name[i]);
        call_guest(c, hos_module_init[i], sp, what);
    }
    call_guest(c, hos_entry_nnMain, sp, "nnMain");
    hos_log("nnMain returned");
    return 0;
}

/* (linux) The window belongs on the process's main thread (SDL), so the game runs on a thread of its own, with the
   stack the guest main thread's lifted code needs (the main thread has the system's 8 MB): libs/src/host/media/host_Window.cpp */
static int game_argc;
static char **game_argv;
/* debug.stress (test-only): a thread that spins until the process ends, a load like another program's: what of a run
   follows its timing shows (ounce check --stress) */
static void stress_thread(void *p) {
    (void)p;
    volatile uint64_t x = 1;
    for (;;) x = x * 6364136223846793005ull + 1;
}
static void game_thread(void *p) {
    (void)p;
    os_exit(game_main(game_argc, game_argv));
}
int main(int argc, char **argv) {
    hos_host_start();
    argv = os_args(&argc, argv);
    char **const args = (char **)calloc((size_t)argc + 1, sizeof *args);   /* (as given: settings_init takes some out) */
    if (args) memcpy(args, argv, (size_t)argc * sizeof *args);
    game_argc = settings_init(argc, argv), game_argv = argv;   /* (the settings first: --options and --set taken out) */
    no_aslr = args && setting_bool(SET_FIXED_ADDRESSES) && os_no_aslr(args);   /* (mem.fixed: before any thread starts) */
    /* --precompile: the builder's last step, the shader pack beside the executable into its shader caches
       (libs/src/vk/vk_precompile.cpp); no window, nothing of the game runs */
    if (game_argc == 2 && !strcmp(argv[1], "--precompile")) {
        int renderer_precompile(void);
        return renderer_precompile();
    }
    const int window = hos_display_init();
    if (window < 0) {
        hos_log_flush();
        return 1;
    }
    {
        const int n = (int)setting_int(SET_DBG_STRESS);
        for (int i = 0; i < n; i++) os_thread_start(stress_thread, NULL, 0, "stress");
        if (n) hos_log("stress: %d threads spin (debug.stress)", n);
    }
    os_thread *t = os_thread_start(game_thread, NULL, 64u << 20, "Game");
    if (!t) {
        fprintf(stderr, "cannot start the game's thread\n");
        return 1;
    }
    if (window) hos_display_loop();   /* (does not return: the window's events until the process ends) */
    os_thread_join(t, OS_FOREVER);
    return 0;
}
