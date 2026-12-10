// A coverage build's writer (ounce build --coverage; docs/ports.md#coverage): the profile counters of libs and hrhost
// (clang's -fprofile-instr-generate, a byte a region) written into the run folder as coverage.profraw, every two
// seconds and at exit. ounce run ends a run with a signal after --seconds, so clang's runtime would never write them
// at exit: this file is the only user of the runtime (its buffer writer), and the link pulls it in by hos_coverage
// (--undefined). The file is replaced whole (a .part renamed over it), so a run stopped at any moment leaves a
// complete profile of its last two seconds but one.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

extern "C" uint64_t __llvm_profile_get_size_for_buffer(void);
extern "C" int __llvm_profile_write_buffer(char* pBuffer);

// (the symbol the coverage build's link asks for, so that this object is linked)
extern "C" __attribute__((visibility("default"))) const int hos_coverage = 1;

namespace {

// (no static destructors: the writer runs at exit, and its thread may still run then)
pthread_mutex_t g_Mutex = PTHREAD_MUTEX_INITIALIZER;
char g_Path[4096];
char g_PartPath[4096 + 8];

void Write() {
    pthread_mutex_lock(&g_Mutex);
    const uint64_t size = __llvm_profile_get_size_for_buffer();
    char* pBuffer = static_cast<char*>(std::malloc(size));
    if (pBuffer != nullptr && __llvm_profile_write_buffer(pBuffer) == 0) {
        const int fd = open(g_PartPath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd >= 0) {
            uint64_t done = 0;
            while (done < size) {
                const ssize_t n = write(fd, pBuffer + done, size - done);
                if (n <= 0) {
                    break;
                }
                done += static_cast<uint64_t>(n);
            }
            close(fd);
            if (done == size) {
                std::rename(g_PartPath, g_Path);
            }
        }
    }
    std::free(pBuffer);
    pthread_mutex_unlock(&g_Mutex);
}

// (the run folder is the game's working directory at its start: ounce run starts it there)
[[gnu::constructor]] void Start() {
    if (getcwd(g_Path, sizeof(g_Path) - 32) == nullptr) {
        std::strcpy(g_Path, ".");
    }
    std::strcat(g_Path, "/coverage.profraw");
    std::snprintf(g_PartPath, sizeof(g_PartPath), "%s.part", g_Path);
    std::atexit(Write);
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            Write();
        }
    }).detach();
}

}  // namespace
