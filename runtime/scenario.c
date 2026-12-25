/* Scenarios: what the player does in a test run and what must hold afterwards (input.scenario=<file>;
   docs/testing.md "Drive a scene with a scenario"). One command a line; '#' starts a comment. Times are in presents:

     wait_until in_play [<n>]      until Link is in play (updated, no map loading, no event playing: hos_player_update,
                                   from the game's patches); with n: in play for n presents in a row
     wait_until settled [<n>]      until the scene is settled (bench.c hos_scene_settled: Link in play, no load, no
                                   texture, shader, file or resource work: what streams in has come); with n: for n
                                   presents in a row
     wait_until frozen <n>         until the world has stood still for n frames (the game's freeze: game_frozen_frames),
                                   so that what still moves a share a frame while frozen has moved as often in every
                                   run; a failure when it already stood still longer as the line starts
     wait <n>                      n presents
     press <button>[+<button>...] [<n>]   held for n presents (default 6), then let go for one
     hold <button>[+...]           held until released
     release <button>[+...] | all
     stick L|R <x> <y> [<n>]       the stick at x, y (-1 to 1, y up); with n: for n presents, then back at rest;
                                   without: until the next stick command for that stick
     repeat <n> ... end            the lines between, n times (nested up to 8 deep)
     mark                          the counts start again from 0
     assert <count>[<effect>] <op> <n>   a count since the start or the last mark against n (op > >= < <= == !=). The
                                   counts are libs' vfx: sets_created, sets_drawn, renderer_draws, particles, stripes,
                                   computes (a compute emitter queued for its frame's dispatch);
                                   [<effect>] counts only the emitter sets whose name starts with <effect>
     log <text>
     effects                       from now on, each emitter set name the first time a set of it is made (to find the
                                   names an action makes: "scenario: effect <name> made at present P")
     code game|ports               (test-only, a twin build) the frames from the next one on run the game's bodies of the
                                   replaced functions debug.orig names, or libs' ports again (libs/src/ounce/ounce_Twin.cpp)
     anchor                        the shots' anchor (shots_from=scenario: a smoke test's anchor = "scenario"): the
                                   shots count their presents from the next present, and stop_anchor from here; the
                                   first anchor a run reaches counts
     anything else                 a command of the game's patches (OoT: games/oot/patches/oot_scenario.c): passed on, the
                                   game takes it on its own thread and answers; the scenario waits for the answer, at
                                   most 600 presents

   The buttons are ounce_InputScript.h's (A B X Y L R ZL ZR PLUS MINUS LS RS LEFT UP RIGHT DOWN). A run with a scenario takes no
   input from the player's devices. The log says what ran: "scenario: line N at present P: <command>", each assert,
   "scenario: FAIL line N: <why>", and at the end "scenario: done at present P: <a> asserts held, <f> failed", which
   ounce test's verdict requires (ounce/builder/src/smoke.rs). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "os.h"
#include "vk_list_api.h"
#include "game_hooks.h"

int hos_hid_button(const char *name, size_t n);   /* (ounce_PlayerInput.cpp: a button's bit, -1 for no button of that name) */

/* ---- the player's state, from the game's patches each time Link is updated */

/* code game | ports: whether the frames from the next one on run the game's bodies of debug.orig's functions (a twin
   build's replace entries, libs/src/ounce/ounce_Twin.cpp) or libs' ports. The game's patches take the asked value at a frame's start
   (OoT: oot_probes.c, the global step), so a frame never runs both */
volatile int hos_code_game_asked;
volatile int hos_code_game;

static volatile int64_t play_present = -1000;   /* (the present of the last update in play) */
static volatile int64_t anchor_at = -1;          /* (the shots' anchor: its present, -1 not yet) */
/* the shots' anchor reached at this present: the shots count from the next (shots_from), once */
static void anchor_here(long long present) {
    if (os_atomic_cas(&anchor_at, -1, present) == -1) gpu_shots_anchor();
}
long long hos_shots_anchor(void) { return os_atomic_load(&anchor_at); }
static volatile int64_t first_play = -1;   /* (the first update in play: its present) */
long long hos_first_in_play(void) { return os_atomic_load(&first_play); }
void hos_player_update(int loading, int event_playing) {
    const long long present = hos_vi_present_number();
    const int state = loading ? 2 : event_playing ? 1 : 0;
    if (!state) os_atomic_store(&play_present, present);
    else os_atomic_store(&play_present, -1000);
    static volatile int last = -1, said, seen;
    if (!state && !os_atomic_xchg(&seen, 1)) {
        os_atomic_store(&first_play, present);
        if (setting_int(SET_SHOTS_FROM) == 1) anchor_here(present);   /* (shots_from=in_play) */
    }
    if (os_atomic_xchg(&last, state) != state && os_atomic_inc(&said) <= 100)
        hos_log("player: %s (present %lld)", state == 2 ? "a map loads" : state ? "an event plays" : "in play", present);
}
long long hos_player_play_present(void) { return os_atomic_load(&play_present); }
static int in_play(long long present) { return present - hos_player_play_present() <= 3; }

/* ---- the counts the asserts read: libs adds what it makes and draws (ounce_Diagnostics.cpp) */

#define WATCHES 8
static volatile int64_t counts[HOS_COUNT_KINDS], named[WATCHES][HOS_COUNT_KINDS];
static char watch[WATCHES][64];
static volatile int watches;
static const char *const count_names[HOS_COUNT_KINDS] = {"sets_created", "sets_drawn", "renderer_draws", "particles", "stripes",
                                                          "computes"};

static volatile int listing;   /* (the effects command: new names are logged) */
static void note_effect(const char *effect) {
    static char seen[256][64];
    static int nseen;
    static os_mutex seen_lock = OS_MUTEX_INIT;
    os_mutex_lock(&seen_lock);
    int i = 0;
    while (i < nseen && strncmp(seen[i], effect, sizeof seen[i] - 1)) i++;
    if (i == nseen && nseen < 256) {
        snprintf(seen[nseen++], sizeof seen[0], "%s", effect);
        hos_log("scenario: effect %s made at present %lld", effect, hos_vi_present_number());
    }
    os_mutex_unlock(&seen_lock);
}

void hos_count(int kind, int64_t amount, const char *effect) {
    if (kind < 0 || kind >= HOS_COUNT_KINDS) return;
    os_atomic_add(&counts[kind], amount);
    if (effect && kind == HOS_COUNT_SETS_CREATED && os_atomic_load(&listing)) note_effect(effect);
    const int w = os_atomic_load(&watches);
    if (!effect || !w) return;
    for (int i = 0; i < w; i++)
        if (!strncmp(effect, watch[i], strlen(watch[i]))) os_atomic_add(&named[i][kind], amount);
}

/* ---- the game's commands: one at a time, passed on and answered */

static char game_text[256], game_answer[256];
static volatile int game_state;   /* (0 none, 1 passed on, 2 taken, 3 answered) */
static int game_ok;
int hos_scenario_take(char *out, size_t cap) {
    if (os_atomic_load(&game_state) != 1 || os_atomic_cas(&game_state, 1, 2) != 1) return 0;
    snprintf(out, cap, "%s", game_text);
    return 1;
}
void hos_scenario_answer(int ok, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(game_answer, sizeof game_answer, fmt, ap);
    va_end(ap);
    game_ok = ok;
    os_atomic_store(&game_state, 3);
}

/* ---- the script */

enum { OP_WAIT_UNTIL, OP_WAIT, OP_PRESS, OP_HOLD, OP_RELEASE, OP_STICK, OP_REPEAT, OP_END, OP_MARK, OP_ASSERT, OP_LOG, OP_EFFECTS, OP_ANCHOR, OP_CODE, OP_GAME };
typedef struct {
    int op, line;
    int64_t n;        /* (presents, a repeat's count, an assert's value) */
    uint64_t buttons;
    int stick;        /* (0 left, 1 right) */
    float x, y;
    int kind, watch;  /* (an assert's count and effect, -1 for every effect) */
    char cmp[3];
    int jump;         /* (a repeat's end, an end's repeat) */
    char text[200];
} Step;
#define MAX_STEPS 512
static Step steps[MAX_STEPS];
static int nsteps = -1, pc, entered, failures, held_asserts, done;
static volatile int loaded;   /* (the file read: steps and nsteps stay as they are) */
static long long step_start, run_from;
static int64_t marked[HOS_COUNT_KINDS], marked_named[WATCHES][HOS_COUNT_KINDS];
static uint64_t buttons_held, buttons_pressed;
static float stick_at[2][2];
static struct { int step; int64_t left; int first; } loops[8];
static int nloops;
static long long last_present = -1;
static os_mutex lock = OS_MUTEX_INIT;

static void fail(const Step *s, const char *fmt, ...) {
    char why[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, sizeof why, fmt, ap);
    va_end(ap);
    failures++;
    hos_log("scenario: FAIL line %d: %s", s ? s->line : 0, why);
}

static int buttons_of(const char *s, uint64_t *out) {
    *out = 0;
    while (*s) {
        const size_t n = strcspn(s, "+");
        const int b = hos_hid_button(s, n);
        if (b < 0) return 0;
        *out |= 1ULL << b;
        s += n;
        if (*s == '+') s++;
    }
    return *out != 0;
}

static int watch_of(const char *name) {
    int w = os_atomic_load(&watches);
    for (int i = 0; i < w; i++)
        if (!strcmp(watch[i], name)) return i;
    if (w == WATCHES || strlen(name) >= sizeof watch[0]) return -2;
    snprintf(watch[w], sizeof watch[w], "%s", name);
    os_atomic_store(&watches, w + 1);
    return w;
}

/* one line into a step: 1, 0 for none (empty, a comment), -1 an error (logged) */
static int parse_line(char *t, int line, Step *s, int *depth, int *open) {
    char *hash = strchr(t, '#');
    if (hash) *hash = 0;
    char word[64] = "", a[200] = "", b[64] = "", c[64] = "", d[64] = "";
    const int n = sscanf(t, "%63s %199s %63s %63s %63s", word, a, b, c, d);
    if (n <= 0) return 0;
    memset(s, 0, sizeof *s);
    s->line = line;
    s->watch = -1;
    {   /* (the line's text after its spaces, for the log and the game) */
        while (*t == ' ' || *t == '\t') t++;
        size_t k = strcspn(t, "\r\n");
        while (k && (t[k - 1] == ' ' || t[k - 1] == '\t')) k--;
        snprintf(s->text, sizeof s->text, "%.*s", (int)k, t);
    }
    char *end;
    if (!strcmp(word, "wait_until")) {
        if (strcmp(a, "in_play") && strcmp(a, "settled") && strcmp(a, "frozen")) goto bad;
        s->op = OP_WAIT_UNTIL, s->kind = !strcmp(a, "settled") ? 1 : !strcmp(a, "frozen") ? 2 : 0, s->n = n > 2 ? strtoll(b, &end, 10) : 1;
        if (n > 2 && (*end || s->n < 1)) goto bad;
        if (s->kind == 2 && n != 3) goto bad;
    } else if (!strcmp(word, "wait")) {
        s->op = OP_WAIT, s->n = strtoll(a, &end, 10);
        if (n != 2 || *end || s->n < 0) goto bad;
    } else if (!strcmp(word, "press") || !strcmp(word, "hold") || !strcmp(word, "release")) {
        s->op = word[0] == 'p' ? OP_PRESS : word[0] == 'h' ? OP_HOLD : OP_RELEASE;
        if (s->op == OP_RELEASE && !strcmp(a, "all")) s->buttons = ~0ULL;
        else if (n < 2 || !buttons_of(a, &s->buttons)) goto bad;
        s->n = 6;
        if (s->op == OP_PRESS && n > 2) {
            s->n = strtoll(b, &end, 10);
            if (*end || s->n < 1) goto bad;
        }
        if (s->op != OP_PRESS && n > 2) goto bad;
    } else if (!strcmp(word, "stick")) {
        s->op = OP_STICK;
        if (n < 4 || (strcmp(a, "L") && strcmp(a, "R"))) goto bad;
        s->stick = a[0] == 'R';
        s->x = strtof(b, &end);
        if (*end || s->x < -1 || s->x > 1) goto bad;
        s->y = strtof(c, &end);
        if (*end || s->y < -1 || s->y > 1) goto bad;
        s->n = 0;
        if (n > 4) {
            s->n = strtoll(d, &end, 10);
            if (*end || s->n < 1) goto bad;
        }
    } else if (!strcmp(word, "repeat")) {
        s->op = OP_REPEAT, s->n = strtoll(a, &end, 10);
        if (n != 2 || *end || s->n < 1 || *depth == 8) goto bad;
        open[(*depth)++] = -1;   /* (the caller puts the step's index) */
    } else if (!strcmp(word, "end")) {
        if (n != 1 || !*depth) goto bad;
        s->op = OP_END;
        (*depth)--;
    } else if (!strcmp(word, "mark")) {
        if (n != 1) goto bad;
        s->op = OP_MARK;
    } else if (!strcmp(word, "assert")) {
        s->op = OP_ASSERT;
        if (n != 4) goto bad;
        char *br = strchr(a, '[');
        if (br) {
            char *close = strchr(br, ']');
            if (!close || close[1] || close == br + 1) goto bad;
            *close = 0, *br = 0;
            s->watch = watch_of(br + 1);
            if (s->watch < 0) goto bad;
        }
        s->kind = -1;
        for (int k = 0; k < HOS_COUNT_KINDS; k++)
            if (!strcmp(a, count_names[k])) s->kind = k;
        if (s->kind < 0) goto bad;
        static const char *const ops[] = {">", ">=", "<", "<=", "==", "!="};
        int ok = 0;
        for (unsigned k = 0; k < sizeof ops / sizeof *ops; k++) ok |= !strcmp(b, ops[k]);
        if (!ok) goto bad;
        snprintf(s->cmp, sizeof s->cmp, "%s", b);
        s->n = strtoll(c, &end, 10);
        if (*end) goto bad;
    } else if (!strcmp(word, "log")) {
        s->op = OP_LOG;
    } else if (!strcmp(word, "effects")) {
        if (n != 1) goto bad;
        s->op = OP_EFFECTS;
    } else if (!strcmp(word, "anchor")) {
        if (n != 1) goto bad;
        s->op = OP_ANCHOR;
    } else if (!strcmp(word, "code")) {
        if (n != 2 || (strcmp(a, "game") && strcmp(a, "ports"))) goto bad;
        s->op = OP_CODE, s->kind = !strcmp(a, "game");
    } else {
        s->op = OP_GAME;
    }
    return 1;
bad:
    hos_log("scenario: line %d: what is \"%s\"? (runtime/scenario.c lists the commands)", line, s->text[0] ? s->text : word);
    return -1;
}

static void load(void) {
    nsteps = 0;
    const char *path = setting_str(SET_INPUT_SCENARIO);
    if (!path || !*path) return;
    FILE *f = fopen(path, "rb");
    if (!f) hos_fatal(NULL, "scenario: input.scenario=%s cannot be read", path);
    char t[512];
    int line = 0, depth = 0, open[8], errors = 0;
    while (fgets(t, sizeof t, f)) {
        line++;
        if (nsteps == MAX_STEPS) hos_fatal(NULL, "scenario: %s has more than %d commands", path, MAX_STEPS);
        Step *s = &steps[nsteps];
        const int r = parse_line(t, line, s, &depth, open);
        if (r < 0) errors++;
        if (r <= 0) continue;
        if (s->op == OP_REPEAT) open[depth - 1] = nsteps;
        if (s->op == OP_END) s->jump = open[depth], steps[open[depth]].jump = nsteps;
        nsteps++;
    }
    fclose(f);
    if (depth) hos_log("scenario: %s: a repeat has no end", path), errors++;
    if (errors) hos_fatal(NULL, "scenario: %s: %d lines not understood (the log names them)", path, errors);
    hos_log("scenario: %s: %d commands", path, nsteps);
    os_atomic_store(&loaded, 1);
}

/* whether a game command of the scenario starts with the text, before its turn (OoT's freeze early holds the clocks
   from the run's start, its first frame among them, which starts before the first controller read: the file is read here
   then) */
int hos_scenario_has(const char *text) {
    if (!os_atomic_load(&loaded)) {
        os_mutex_lock(&lock);
        if (nsteps < 0) load();
        os_mutex_unlock(&lock);
    }
    for (int i = 0; i < nsteps; i++)
        if (steps[i].op == OP_GAME && !strncmp(steps[i].text, text, strlen(text))) return 1;
    return 0;
}

static int quiet(void) {   /* (a loop's later rounds: not logged line by line) */
    for (int i = 0; i < nloops; i++)
        if (!loops[i].first) return 1;
    return 0;
}

static volatile int64_t done_at = -1;
long long hos_scenario_done(void) { return os_atomic_load(&done_at); }
static void finish(long long now) {
    done = 1;
    os_atomic_store(&done_at, now);
    hos_log("scenario: done at present %lld: %d asserts held, %d failed", now, held_asserts, failures);
}

/* one present of the script: the steps that end now, up to the next one that waits */
static void step(long long now) {
    while (!done) {
        if (pc >= nsteps) {
            finish(now);
            return;
        }
        Step *s = &steps[pc];
        if (!entered) {
            entered = 1, step_start = now, run_from = -1;
            if (s->op != OP_END && s->op != OP_ASSERT && !quiet())
                hos_log("scenario: line %d at present %lld: %s", s->line, now, s->text);
            if (s->op == OP_GAME) {
                snprintf(game_text, sizeof game_text, "%s", s->text);
                os_atomic_store(&game_state, 1);
            }
        }
        const long long t = now - step_start;
        switch (s->op) {
        case OP_WAIT_UNTIL:
            if (s->kind == 2) {
                const int f = game_frozen_frames();
                if (t == 0 && f > s->n) {
                    fail(s, "the world stood still for %d frames already, past %lld", f, (long long)s->n);
                } else if (f < s->n) {
                    return;
                }
                hos_log("scenario: line %d: frozen for %d frames at present %lld", s->line, f, now);
                break;
            }
            if (s->kind ? !hos_scene_settled() : !in_play(now)) {
                run_from = -1;
                return;
            }
            if (run_from < 0) run_from = now;
            if (now - run_from + 1 < s->n) return;
            break;
        case OP_WAIT:
            if (t < s->n) return;
            break;
        case OP_PRESS:
            if (t < s->n) {
                buttons_pressed = s->buttons;
                return;
            }
            buttons_pressed = 0;
            if (t == s->n) return;   /* (let go for a present) */
            break;
        case OP_HOLD: buttons_held |= s->buttons; break;
        case OP_RELEASE:
            buttons_held &= ~s->buttons;
            if (s->buttons == ~0ULL) stick_at[0][0] = stick_at[0][1] = stick_at[1][0] = stick_at[1][1] = 0;
            break;
        case OP_STICK:
            stick_at[s->stick][0] = s->x, stick_at[s->stick][1] = s->y;
            if (s->n && t < s->n) return;
            if (s->n) stick_at[s->stick][0] = stick_at[s->stick][1] = 0;
            break;
        case OP_REPEAT:
            loops[nloops].step = pc, loops[nloops].left = s->n, loops[nloops].first = 1, nloops++;
            break;
        case OP_END:
            if (--loops[nloops - 1].left > 0) {
                loops[nloops - 1].first = 0;
                pc = s->jump + 1, entered = 0;
                continue;
            }
            nloops--;
            break;
        case OP_MARK:
            for (int k = 0; k < HOS_COUNT_KINDS; k++) {
                marked[k] = os_atomic_load(&counts[k]);
                for (int w = 0; w < WATCHES; w++) marked_named[w][k] = os_atomic_load(&named[w][k]);
            }
            break;
        case OP_ASSERT: {
            const int64_t v = s->watch < 0 ? os_atomic_load(&counts[s->kind]) - marked[s->kind]
                                           : os_atomic_load(&named[s->watch][s->kind]) - marked_named[s->watch][s->kind];
            const char *c = s->cmp;
            const int ok = !strcmp(c, ">") ? v > s->n : !strcmp(c, ">=") ? v >= s->n : !strcmp(c, "<") ? v < s->n
                         : !strcmp(c, "<=") ? v <= s->n : !strcmp(c, "==") ? v == s->n : v != s->n;
            char what[96];
            snprintf(what, sizeof what, "%s%s%s%s", count_names[s->kind], s->watch < 0 ? "" : "[",
                     s->watch < 0 ? "" : watch[s->watch], s->watch < 0 ? "" : "]");
            if (ok) {
                held_asserts++;
                hos_log("scenario: assert line %d held at present %lld: %s = %lld %s %lld", s->line, now, what, (long long)v, c,
                        (long long)s->n);
            } else {
                fail(s, "%s = %lld, wanted %s %lld (present %lld)", what, (long long)v, c, (long long)s->n, now);
            }
            break;
        }
        case OP_LOG: break;
        case OP_EFFECTS: os_atomic_store(&listing, 1); break;
        case OP_ANCHOR:
            if (setting_int(SET_SHOTS_FROM) == 2) anchor_here(now);   /* (shots_from=scenario) */
            break;
        case OP_CODE: os_atomic_store(&hos_code_game_asked, s->kind); break;
        case OP_GAME: {
            const int g = os_atomic_load(&game_state);
            if (g == 3) {
                if (game_ok) hos_log("scenario: line %d: %s", s->line, game_answer);
                else fail(s, "%s: %s", s->text, game_answer);
                os_atomic_store(&game_state, 0);
                break;
            }
            if (t < 600) return;
            if (g == 1 && os_atomic_cas(&game_state, 1, 0) == 1) fail(s, "%s: no part of the game took it in 600 presents", s->text);
            else if (g == 2) fail(s, "%s: the game took it but did not answer in 600 presents", s->text);
            else return;   /* (taken just now: the answer comes) */
            break;
        }
        }
        pc++, entered = 0;
    }
}

/* each controller read (ounce_PlayerInput.cpp): the scenario's buttons and sticks added; 1 while a scenario runs (the player's
   devices then count for nothing) */
int hos_scenario_input(uint64_t *buttons, int32_t stick[4]) {
    if (nsteps == 0) return 0;
    os_mutex_lock(&lock);
    if (nsteps < 0) load();
    if (nsteps > 0) {
        const long long now = hos_vi_present_number();
        if (now != last_present) last_present = now, step(now);
        *buttons |= buttons_held | buttons_pressed;
        for (int i = 0; i < 2; i++)
            if (stick_at[i][0] || stick_at[i][1])
                stick[2 * i] = (int32_t)(stick_at[i][0] * 32767), stick[2 * i + 1] = (int32_t)(stick_at[i][1] * 32767);
    }
    os_mutex_unlock(&lock);
    return nsteps > 0;
}
