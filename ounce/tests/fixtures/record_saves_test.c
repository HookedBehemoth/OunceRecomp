#define _GNU_SOURCE
#include "os.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
@PIECES@
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL:%d %s\n", __LINE__, #x); return 1; } } while (0)
static int exists(const char *base, const char *rel) {
    char p[PATH_MAX];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", base, rel);
    return stat(p, &st) == 0;
}
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    /* a window run's save folder is the data folder: saves, the game's data folder with its recordings, and the
       recording being made inside it (hos_main.c copies before the game starts, into <data>/oot/rec/<name>/user) */
    char data[PATH_MAX], rec[PATH_MAX], user[PATH_MAX], cmd[4 * PATH_MAX];
    snprintf(data, sizeof data, "%s/data", argv[1]);
    snprintf(rec, sizeof rec, "%s/oot/rec/disco", data);
    snprintf(user, sizeof user, "%s/user", rec);
    snprintf(cmd, sizeof cmd,
             "mkdir -p '%s/save/0100/u1' '%s/temp/0100' '%s/cache/0100/0' '%s/oot/golden/kokiri' '%s/oot/rec/old/user/save' '%s' && "
             "echo s > '%s/save/0100/u1/progress.sav' && echo c > '%s/cache/0100/0/c.bin' && echo g > '%s/oot/golden/kokiri/g.txt' && "
             "echo stale > '%s/stale.txt'",
             data, data, data, data, data, user, data, data, data, user);
    CHECK(system(cmd) == 0);
    CHECK(copy_saves(data, user));
    CHECK(exists(user, "save/0100/u1/progress.sav"));
    CHECK(exists(user, "temp/0100"));
    CHECK(exists(user, "cache/0100/0/c.bin"));
    CHECK(!exists(user, "oot"));          /* (not the recordings, golden runs or pictures: no copy of itself inside) */
    CHECK(!exists(user, "stale.txt"));    /* (afresh) */
    /* again over a recording that holds one: still one level */
    CHECK(copy_saves(data, user));
    CHECK(!exists(user, "oot") && exists(user, "save/0100/u1/progress.sav"));
    /* a save folder without some of the parts */
    char bare[PATH_MAX], out[PATH_MAX];
    snprintf(bare, sizeof bare, "%s/bare", argv[1]);
    snprintf(out, sizeof out, "%s/bare_out", argv[1]);
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/save'", bare);
    CHECK(system(cmd) == 0);
    CHECK(copy_saves(bare, out));
    CHECK(exists(out, "save") && !exists(out, "temp"));
    return 0;
}
