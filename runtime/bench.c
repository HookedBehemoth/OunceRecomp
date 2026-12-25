/* bench=<frames>[,<ready frames>[,<GPU frames>[,noplay]]]: a benchmark run, for numbers that compare between runs. The game steps exactly 1/60 s of
   game time a frame whatever the wall time (games' frame_rate.c: a 60th a frame) and presents unpaced
   (hos_window_acquire waits for nothing). Once the scene is ready, every part of it settled for <ready frames> presents in a
   row (60 by default), it runs <frames> more presents, writes bench.csv in the working folder (the run's), logs a summary
   and exits with code 0. The parts: in play (Link updated in the last presents, no map load, no event playing: games/oot/patches/oot_probes.c hos_oot_player_update),
   no texture work (agl::TextureDataMgr's "work pending", docs/direct/texture-streaming.md), no shader work (the back end's
   shader jobs queued or running, and no draw skipped for a shader not ready), no streaming (no file read by the game since
   the last present), the resource system quiet (resource_work); noplay leaves out "in play" (a game whose patches name no
   player, or a scene with none). <GPU frames>: the back end measures the first of the measured frames by pass
   (libs/src/vk/vk_passtime.h; 0: only debug.pstats=bench's present). Unset: off, and nothing here runs but the checks of hos_bench_on. */
#include "hos.h"
#include "game_hooks.h"
#include "bench.h"
#include "os.h"
#include "renderer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void renderer_stats(int64_t *draws, int64_t *skipped, int64_t *pipelines);   /* (the back end's: libs/include/vk/vk_api.h) */
double hos_log_seconds(void);   /* (the log's seconds since the process started) */
#include "game_hooks.h"   /* (game_clock: the game's clock in 1/60 s) */

static int frames_wanted = -1, ready_need = 60, gpu_frames = -1, need_play = 1;
int hos_bench_on(void) {
    if (frames_wanted < 0) {
        const char *e = setting_str(SET_BENCH);
        frames_wanted = atoi(e) > 0 ? atoi(e) : 0;
        const char *k = strchr(e, ',');
        if (k && atoi(k + 1) > 0) ready_need = atoi(k + 1);
        const char *g = k ? strchr(k + 1, ',') : NULL;
        if (g) gpu_frames = atoi(g + 1) > 0 ? atoi(g + 1) : 0;
        if (g && strstr(g, ",noplay")) need_play = 0;
        /* (the back end's passtime reads its stamps a few presents after its window: within the measured frames) */
        if (gpu_frames > frames_wanted - 8) gpu_frames = frames_wanted > 8 ? frames_wanted - 8 : 0;
    }
    return frames_wanted;
}

/* ---- CPU time by part of the frame's work ----
   Each thread keeps, from its first recording or back-end call on: its CPU time inside the game's command-buffer
   recordings (BeginRecording to EndRecording, outermost; hos_bench_recording), and its time inside the back end's calls
   (by the TSC: a clock read by a system call around each call cost more than the calls; bench_wrap), in and out of a recording. The measured
   frames' change of these, with each thread's CPU time, gives four parts:
   - guest draw: recording time less the back end's part of it (the game building its NVN commands, the host's NVN layer
     included);
   - host draw: the back end's calls on any thread, and its own threads ("direct ..." names);
   - guest logic: the rest of the game's frame threads (main thread, module workers, BaseProc executors, navigation);
   - other: every other thread (Presentation Thread outside the back end, audio, resources, shader workers, ...). */
typedef struct {
    uint32_t tid;
    int depth;
    int64_t span_cpu0, span_be0;   /* (the open recording's start: CPU time, back-end time) */
    volatile int64_t rec_cpu, be_ns, be_in;   /* (ns: in recordings, in back-end calls, of them in recordings) */
} BenchThread;
#define BENCH_THREADS 512
static BenchThread bench_threads[BENCH_THREADS];
static int32_t bench_nthreads;
static _Thread_local BenchThread *bench_me;
static double tsc_ns = 0.25;   /* (ns a TSC tick: measured from the wrap to the measured frames' start, a 4 GHz guess before) */
static uint64_t wrap_tsc;
static int64_t wrap_ns;
static BenchThread *bench_thread(void) {
    if (bench_me) return bench_me;
    const int32_t i = os_atomic_inc(&bench_nthreads) - 1;
    static BenchThread spare;
    if (i >= BENCH_THREADS) return bench_me = &spare;
    bench_threads[i].tid = os_tid();
    return bench_me = &bench_threads[i];
}
void hos_bench_recording(int begin) {
    if (frames_wanted <= 0) return;
    BenchThread *t = bench_thread();
    if (begin) {
        if (t->depth++) return;
        t->span_cpu0 = os_self_cpu_ns(), t->span_be0 = t->be_ns;
    } else if (t->depth > 0 && !--t->depth) {
        __atomic_store_n(&t->rec_cpu, t->rec_cpu + os_self_cpu_ns() - t->span_cpu0, __ATOMIC_RELAXED);
        __atomic_store_n(&t->be_in, t->be_in + t->be_ns - t->span_be0, __ATOMIC_RELAXED);
    }
}
static void be_add(int64_t ns) {
    BenchThread *t = bench_thread();
    __atomic_store_n(&t->be_ns, t->be_ns + ns, __ATOMIC_RELAXED);
}
/* (bench_wrap removed: direct gpu_* calls) */

/* One snapshot of every thread: its CPU time (the system's), and its recording and back-end times */
typedef struct { uint32_t tid; char name[20]; int64_t cpu, rec, be, be_in; } PartRow;
typedef struct { PartRow *r; int n, cap; } PartRows;
static void part_add(void *ctx, uint32_t tid, const char *thread, int64_t cpu_ns) {
    PartRows *p = (PartRows *)ctx;
    if (p->n == p->cap) return;
    PartRow *r = &p->r[p->n++];
    memset(r, 0, sizeof *r);
    r->tid = tid, r->cpu = cpu_ns;
    snprintf(r->name, sizeof r->name, "%s", thread);
    const int n = __atomic_load_n(&bench_nthreads, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n && i < BENCH_THREADS; i++)
        if (bench_threads[i].tid == tid) {
            r->rec = __atomic_load_n(&bench_threads[i].rec_cpu, __ATOMIC_RELAXED), r->be = __atomic_load_n(&bench_threads[i].be_ns, __ATOMIC_RELAXED);
            r->be_in = __atomic_load_n(&bench_threads[i].be_in, __ATOMIC_RELAXED);
            break;
        }
}
static int part_sample(PartRow *rows, int cap) {
    PartRows p = {rows, 0, cap};
    os_threads_cpu(part_add, &p);
    return p.n;
}
static int frame_thread(const char *name) {
    static const char *const prefixes[] = {"sead::MainThrea", "ModuleSystemWor", "BaseProcExecuto", "NavMesh"};
    for (size_t i = 0; i < sizeof prefixes / sizeof *prefixes; i++)
        if (!strncmp(name, prefixes[i], strlen(prefixes[i]))) return 1;
    return 0;
}
/* The four parts over the measured frames, ms a frame */
static void parts_report(const PartRow *a, int na, const PartRow *b, int nb, int frames) {
    double logic = 0, gdraw = 0, hdraw = 0, other = 0, h_own = 0, rec_all = 0;
    for (int i = 0; i < nb; i++) {
        PartRow d = b[i];
        for (int k = 0; k < na; k++)
            if (a[k].tid == b[i].tid) { d.cpu -= a[k].cpu, d.rec -= a[k].rec, d.be -= a[k].be, d.be_in -= a[k].be_in; break; }
        if (!strncmp(d.name, "direct ", 7)) { hdraw += d.cpu, h_own += d.cpu; continue; }
        double draw = (double)(d.rec - d.be_in), rest = (double)d.cpu - draw - (double)d.be;
        if (draw < 0) draw = 0;
        if (rest < 0) rest = 0;   /* (the system's CPU time counts in 10 ms ticks: a thread's last tick can be short) */
        gdraw += draw, hdraw += (double)d.be, rec_all += (double)d.rec;
        if (frame_thread(d.name)) logic += rest;
        else other += rest;
    }
    const double f = frames > 0 ? 1e6 * frames : 1e6;
    hos_log("bench: CPU a frame: guest logic %.3f ms, guest draw %.3f ms, host draw %.3f ms, other %.3f ms (host draw on its own "
            "threads %.3f ms; recordings %.3f ms; TSC %.4f ns a tick)", logic / f, gdraw / f, hdraw / f, other / f, h_own / f, rec_all / f, tsc_ns);
}

/* The scene is watched for a benchmark, for pacing=settled (ounce_Presents.cpp) and for a scenario (its wait_until settled,
   scenario.c): the counters below are kept only then */
int hos_scene_watched(void) {
    static int on = -1;
    if (on < 0) on = hos_bench_on() || setting_int(SET_PACING) == 2 || *setting_str(SET_INPUT_SCENARIO);
    return on;
}

static int64_t fs_reads;   /* (the game's file reads, nn_fs.c) */
/* A line at a present or a file read, every 5 s at most: a test's run is hung when none has come for minutes, and only
   then (ounce/core/src/run.rs), however slowly a busy PC takes it to its last present */
static void progress(void) {
    static int64_t next;
    const int64_t now = hos_now_ns();
    int64_t at = __atomic_load_n(&next, __ATOMIC_RELAXED);
    if (now < at || !__atomic_compare_exchange_n(&next, &at, now + 5000000000LL, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    hos_log("progress: %lld file reads", (long long)__atomic_load_n(&fs_reads, __ATOMIC_RELAXED));
    hos_log_flush();
}
void hos_scene_fs_read(void) {
    __atomic_add_fetch(&fs_reads, 1, __ATOMIC_RELAXED);
    progress();
}

/* A message the game's worker threads took from their queues (hos_scene_message, from the game's patches): counted by
   thread group (the name without its trailing digits) while the scene is watched */
#define MSG_GROUPS 64
static char msg_name[MSG_GROUPS][24];
static int64_t msg_count[MSG_GROUPS];
static int msg_groups;
static os_mutex msg_lock = OS_MUTEX_INIT;
static _Thread_local int msg_group = -1;
static int msg_group_of(const char *name) {
    char g[24];
    size_t m = strlen(name);
    if (m >= sizeof g) m = sizeof g - 1;
    memcpy(g, name, m);
    while (m && ((g[m - 1] >= '0' && g[m - 1] <= '9') || g[m - 1] == ' ' || g[m - 1] == '_')) m--;
    g[m] = 0;
    os_mutex_lock(&msg_lock);
    int i = 0;
    while (i < msg_groups && strcmp(msg_name[i], g)) i++;
    if (i == msg_groups && i < MSG_GROUPS) snprintf(msg_name[i], sizeof msg_name[i], "%s", g), msg_groups++;
    os_mutex_unlock(&msg_lock);
    return i;
}
void hos_scene_message(void) {
    if (!hos_scene_watched()) return;
    if (msg_group < 0) {
        HosThread *t = hos_self();
        msg_group = msg_group_of(t ? hos_thread_name(t) : "host");
    }
    if (msg_group < MSG_GROUPS) __atomic_add_fetch(&msg_count[msg_group], 1, __ATOMIC_RELAXED);
}
/* The resource system's work in a frame: messages its loading threads took since the last call, past the one a frame that
   Resource Control and Resource Memory take in play. In play these are quiet but for BaseProcCreateAndDelete's few every 4 s
   (a scene of few actors); a map's load and what it requests after the player is in play (actors, models, effects: ARes Loading,
   GeneralFormatAsync, ParallelDecompThread, read from the archives in memory, so no file read shows it) take hundreds */
static int64_t resource_work(void) {
    static const char *const names[] = {"Resource Control", "Resource Memory", "ARes Loading", "GeneralFormatAsync", "ParallelDecompThread",
                                        "BaseProcCreateAndDelete"};
    enum { N = sizeof names / sizeof names[0] };
    static int64_t seen[N];
    int64_t work = 0;
    const int n = __atomic_load_n(&msg_groups, __ATOMIC_ACQUIRE);
    for (int k = 0; k < N; k++) {
        int64_t v = 0;
        for (int i = 0; i < n; i++)
            if (!strcmp(msg_name[i], names[k])) v = __atomic_load_n(&msg_count[i], __ATOMIC_RELAXED);
        const int64_t d = v - seen[k];
        seen[k] = v;
        work += k < 2 ? (d > 1 ? d - 1 : 0) : d;
    }
    return work;
}
/* (diagnostic) the messages each group took since the last call, the groups that took any */
static void msg_log(const char *when) {
    static int64_t seen[MSG_GROUPS];
    char line[1500];
    int len = 0;
    const int n = __atomic_load_n(&msg_groups, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n && len < (int)sizeof line - 64; i++) {
        const int64_t v = __atomic_load_n(&msg_count[i], __ATOMIC_RELAXED);
        if (v != seen[i]) len += snprintf(line + len, sizeof line - (size_t)len, " %s %lld,", msg_name[i], (long long)(v - seen[i]));
        seen[i] = v;
    }
    hos_log("bench: messages %s:%s", when, len ? line : " none");
}

/* ---- the scene at each present (ounce_Presents.cpp hos_window_presented, the Presentation Thread, while watched): its parts
   settled, one bit each (bench.h): Link in play (updated within the last presents, no map load, no event playing:
   the game's patches' hos_player_update; noplay leaves it out), no texture work, no shader work (no shader job queued
   or running, no draw skipped for a shader not ready since the last present), no file read since the last present,
   the resource system quiet (resource_work). A benchmark measures once every part has been settled for its ready
   frames in a row; pacing=settled presents unpaced while every part is */
typedef struct {
    unsigned settled;
    int64_t jobs, waiting, reads, resources;   /* (shader jobs; draws waiting for a shader, file reads and resource
                                                   messages since the last present) */
} Scene;
static Scene scene;   /* (the Presentation Thread's) */
static volatile int scene_all;   /* (every part settled at the last present: read by the frame's acquire) */
void hos_scene_present(void) {
    static int64_t last_waiting, last_reads;
    progress();
    int64_t draws, waiting, jobs;
    renderer_stats(&draws, &waiting, &jobs);
    const int64_t reads = __atomic_load_n(&fs_reads, __ATOMIC_RELAXED);
    Scene s = {0, jobs, waiting - last_waiting, reads - last_reads, resource_work()};
    last_waiting = waiting, last_reads = reads;
    if (!need_play || hos_vi_present_number() - hos_player_play_present() <= 3) s.settled |= BENCH_PLAY;
    if (game_textures_settled()) s.settled |= BENCH_TEXTURES;
    if (!s.jobs && !s.waiting) s.settled |= BENCH_SHADERS;
    if (!s.reads) s.settled |= BENCH_STREAMING;
    if (!s.resources) s.settled |= BENCH_RESOURCES;
    scene = s;
    __atomic_store_n(&scene_all, s.settled == BENCH_ALL, __ATOMIC_RELAXED);
    /* (pacing=settled: each 600 presents, how many were unpaced and the parts that held the others paced) */
    static int64_t unpaced, held[5];
    if (setting_int(SET_PACING) != 2) return;
    if (s.settled == BENCH_ALL) unpaced++;
    for (int b = 0; b < 5; b++)
        if (!(s.settled & (1u << b))) held[b]++;
    const int64_t p = hos_vi_present_number();
    if (p % 600 == 599) {
        hos_log("scene: presents %lld to %lld: %lld unpaced; paced while not settled: play %lld, textures %lld, shaders %lld, "
                "streaming %lld, resources %lld", (long long)(p - 599), (long long)p, (long long)unpaced, (long long)held[0],
                (long long)held[1], (long long)held[2], (long long)held[3], (long long)held[4]);
        unpaced = 0;
        memset(held, 0, sizeof held);
    }
}
int hos_scene_settled(void) { return __atomic_load_n(&scene_all, __ATOMIC_RELAXED); }

typedef struct {
    double wall_ms, game_step;
    int64_t draws, waiting, shader_jobs, fs_reads, lists, list_calls;
} BenchRow;

/* ---- CPU time by thread group (the group is the thread's name without its trailing digits) ---- */
#define CPU_GROUPS 48
typedef struct { char name[20]; double secs; } CpuGroup;
typedef struct { CpuGroup *g; int n; } CpuGroups;
static void cpu_add(void *ctx, uint32_t tid, const char *thread, int64_t cpu_ns) {
    (void)tid;
    CpuGroups *c = (CpuGroups *)ctx;
    char name[20];
    snprintf(name, sizeof name, "%s", thread);
    size_t m = strlen(name);
    while (m && ((name[m - 1] >= '0' && name[m - 1] <= '9') || name[m - 1] == ' ' || name[m - 1] == '_' || name[m - 1] == '-')) m--;
    name[m] = 0;
    int i = 0;
    while (i < c->n && strcmp(c->g[i].name, name)) i++;
    if (i == c->n) {
        if (c->n == CPU_GROUPS) return;
        snprintf(c->g[c->n].name, sizeof c->g[c->n].name, "%s", name), c->g[c->n].secs = 0, c->n++;
    }
    c->g[i].secs += cpu_ns / 1e9;
}
static int cpu_sample(CpuGroup *g) {
    CpuGroups c = {g, 0};
    os_threads_cpu(cpu_add, &c);
    return c.n;
}

static void bench_finish(const BenchRow *rows, int n, double ready_at, const CpuGroup *cpu0, int ncpu0, const PartRow *part0, int npart0) {
    FILE *f = fopen("bench.csv", "w");
    if (f) {
        fputs("frame,wall_ms,game_step,draws,draws_waiting,shader_jobs,fs_reads,lists_made,list_calls\n", f);
        for (int i = 0; i < n; i++)
            fprintf(f, "%d,%.4f,%.4f,%lld,%lld,%lld,%lld,%lld,%lld\n", i, rows[i].wall_ms, rows[i].game_step, (long long)rows[i].draws,
                    (long long)rows[i].waiting, (long long)rows[i].shader_jobs, (long long)rows[i].fs_reads, (long long)rows[i].lists,
                    (long long)rows[i].list_calls);
        fclose(f);
    } else {
        hos_log("bench: could not write bench.csv");
    }
    double *ms = malloc(sizeof(double) * 2 * (size_t)n);
    if (!ms) return;
    int64_t draws = 0;
    for (int i = 0; i < n; i++)
        ms[i] = rows[i].wall_ms, ms[n + i] = rows[i].game_step, draws += rows[i].draws;
    const int64_t steps_off = bench_steps_off(ms + n, n);   /* (before ms + n becomes bench_summary's scratch) */
    const BenchSummary s = bench_summary(ms, n, ms + n);
    free(ms);
    hos_log("bench: %d frames in %.3f s (ready at %.2f s): frame mean %.3f ms, median %.3f, p99 %.3f, max %.3f; %.1f draws a "
            "frame; game steps not 1/60 s: %lld", n, s.total / 1e3, ready_at, s.mean, s.median, s.p99, s.max, (double)draws / n,
            (long long)steps_off);
    game_bench_report();
    CpuGroup cpu1[CPU_GROUPS];
    const int ncpu1 = cpu_sample(cpu1);
    if (ncpu1) {   /* (the CPU seconds of the measured frames by thread group, the busiest first) */
        CpuGroup d[CPU_GROUPS];
        for (int i = 0; i < ncpu1; i++) {
            d[i] = cpu1[i];
            for (int k = 0; k < ncpu0; k++)
                if (!strcmp(cpu0[k].name, cpu1[i].name)) d[i].secs -= cpu0[k].secs;
        }
        char line[1024];
        int len = 0;
        double all = 0;
        for (int i = 0; i < ncpu1; i++) all += d[i].secs;
        for (int shown = 0; shown < 10; shown++) {
            int best = -1;
            for (int i = 0; i < ncpu1; i++)
                if (d[i].secs > 0.005 && (best < 0 || d[i].secs > d[best].secs)) best = i;
            if (best < 0) break;
            len += snprintf(line + len, len < (int)sizeof line ? sizeof line - (size_t)len : 0, "%s %s %.2f", shown ? "," : "",
                            d[best].name, d[best].secs);
            d[best].secs = 0;
        }
        hos_log("bench: CPU %.2f s over the frames, by thread group:%s", all, len ? line : " none");
    }
    PartRow *part1 = malloc(sizeof(PartRow) * BENCH_THREADS);
    if (part1) {
        parts_report(part0, npart0, part1, part_sample(part1, BENCH_THREADS), n);
        free(part1);
    }
}

/* At each present (ounce_Presents.cpp hos_window_presented, the Presentation Thread), while on */
void hos_bench_present(int64_t now) {
    static enum { WAIT, RUN, DONE } state;
    static BenchReady ready;
    static int64_t last_now, last_draws, last_waiting, last_reads, last_lists, last_calls, frames_seen;
    static double last_clock, ready_at;
    static BenchRow *rows;
    static int nrows, ncpu0;
    static int64_t blocked[BENCH_PARTS];
    static long long play_since = -1;   /* (the present the current stretch in play began at) */   /* (the frames each part was not settled while waiting: what the wait was for) */
    static CpuGroup cpu0[CPU_GROUPS];
    static PartRow *part0;
    static int npart0;
    if (state == DONE) return;
    int64_t draws, waiting, jobs;
    renderer_stats(&draws, &waiting, &jobs);
    int64_t lists, calls;
    gpu_list_counts(&lists, &calls);
    const int64_t reads = __atomic_load_n(&fs_reads, __ATOMIC_RELAXED);
    const double clock = game_clock();
    frames_seen++;
    if (state == WAIT && frames_seen % 60 == 0) {
        char when[64];
        snprintf(when, sizeof when, "%s, 60 frames to present %lld", state == WAIT ? "waiting" : "measuring", hos_vi_present_number());
        msg_log(when);
    }
    if (state == WAIT) {
        const long long present = hos_vi_present_number();
        const unsigned settled = scene.settled;   /* (hos_scene_present, just before) */
        for (int i = 0; i < BENCH_PARTS; i++) blocked[i] += !(settled & (1u << i));
        if (!(settled & BENCH_PLAY)) play_since = -1;
        else if (play_since < 0) play_since = present;
        if (bench_ready_frame(&ready, settled, ready_need)) {
            ready_at = hos_log_seconds();
            hos_log("bench: ready at %.2f s since the start (present %lld, in play since present %lld; %d frames settled in a row), "
                    "%d frames to run; frames not settled before: in play %lld, textures %lld, shaders %lld, streaming %lld, resources %lld",
                    ready_at, present, play_since, ready_need, frames_wanted, (long long)blocked[0], (long long)blocked[1], (long long)blocked[2],
                    (long long)blocked[3], (long long)blocked[4]);
            rows = calloc((size_t)frames_wanted, sizeof *rows);
            if (!rows) { hos_log("bench: no memory for the rows"); state = DONE; return; }
            ncpu0 = cpu_sample(cpu0);
            part0 = malloc(sizeof(PartRow) * BENCH_THREADS);
            npart0 = part0 ? part_sample(part0, BENCH_THREADS) : 0;
            if (wrap_tsc && __builtin_ia32_rdtsc() > wrap_tsc) tsc_ns = (double)(hos_now_ns() - wrap_ns) / (double)(__builtin_ia32_rdtsc() - wrap_tsc);
            if (gpu_frames >= 0) gpu_measure((uint32_t)gpu_frames);   /* (the GPU by pass; pstats:bench's present) */
            state = RUN;
        } else if (frames_seen % 600 == 0) {
            hos_log("bench: not ready at present %lld: in play %d, texture work %s, shader jobs %lld, draws waiting for a shader %lld, "
                    "file reads %lld, resource messages %lld", present, !!(settled & BENCH_PLAY), settled & BENCH_TEXTURES ? "none" : "pending",
                    (long long)scene.jobs, (long long)scene.waiting, (long long)scene.reads, (long long)scene.resources);
        }
    } else {
        BenchRow *r = &rows[nrows++];
        r->wall_ms = (now - last_now) / 1e6;
        r->game_step = clock - last_clock;
        r->draws = draws - last_draws, r->waiting = waiting - last_waiting, r->shader_jobs = jobs, r->fs_reads = reads - last_reads;
        r->lists = lists - last_lists, r->list_calls = calls - last_calls;
        if (nrows == frames_wanted) {
            state = DONE;
            bench_finish(rows, nrows, ready_at, cpu0, ncpu0, part0, npart0);
            hos_log_flush();
            os_exit(0);
        }
    }
    last_now = now, last_draws = draws, last_waiting = waiting, last_reads = reads, last_lists = lists;
    last_calls = calls, last_clock = clock;
}
