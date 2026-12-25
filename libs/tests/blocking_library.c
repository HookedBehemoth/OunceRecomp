/* Its constructor does not return: the thread that loads it keeps the loader's lock (test_crash.cpp) */
#include <unistd.h>

__attribute__((constructor)) static void Block(void) {
    for (;;) pause();
}
