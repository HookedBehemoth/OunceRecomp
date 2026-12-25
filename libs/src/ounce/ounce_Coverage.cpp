// A coverage build's writer (ounce build --coverage; docs/ports.md#coverage): the profile counters of libs and hrhost
// (clang's -fprofile-instr-generate, a byte a region) written into the run folder as coverage.profraw, every two
// seconds and at exit. ounce run ends a run with a signal after --seconds, so clang's runtime would never write them
// at exit: this file is the only user of the runtime (its buffer writer), and the link pulls it in by hos_coverage
// (--undefined). The file is replaced whole (a .part renamed over it), so a run stopped at any moment leaves a
// complete profile of its last two seconds but one. Beside it, nvn_calls.tsv: the game's call sites of NVN procs
// (CountNvnCall below).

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
extern "C" const int hos_coverage = 1;

struct GuestContext;
extern "C" {
/// an NVN proc (runtime/patch.h): while hos_proc_hook is set at the start, every proc the game gets is its counted
/// entry (runtime/nvn_native.c), which asks the hook first
struct HosProc {
    const char* name;
    volatile int32_t calls, listed;
};
extern int (*hos_proc_hook)(HosProc* p, GuestContext* c);   // (1: the call is not made)
}

namespace {

// Who calls NVN (docs/graphics/seam/nvn-ownership.md, ounce nvn): each proc call's guest return address (x30 of the
// context the proc gets) and proc, counted, written into the run folder as nvn_calls.tsv beside the profile. A game
// function's call through a proc pointer (BLR) leaves its return address there; libs' calls (frame_spine.c call_host)
// and the host's give a context of their own, whose x30 is 0. A site a slot of an open-addressed table, its key the
// return address and the proc together; a full table drops the new sites and says so in the file
struct NvnSite {
    uint64_t lr;
    const HosProc* pProc;
    uint64_t calls;
};
constexpr uint32_t kNvnSites = 1u << 16;
NvnSite g_NvnSites[kNvnSites];
uint64_t g_NvnDropped;
char g_NvnPath[4096];
char g_NvnPartPath[4096 + 8];

int CountNvnCall(HosProc* pProc, GuestContext* pContext) {
    // (the context's x30: HOS_CTX_X 0, eight bytes a register, libs/include/guest/hos_guest.h)
    const uint64_t lr = reinterpret_cast<const uint64_t*>(pContext)[30];
    const uint64_t key = lr ^ reinterpret_cast<uintptr_t>(pProc);
    uint32_t k = static_cast<uint32_t>((key * 0x9e3779b97f4a7c15ull) >> 48) & (kNvnSites - 1);
    for (uint32_t probe = 0; probe < kNvnSites; probe++, k = (k + 1) & (kNvnSites - 1)) {
        NvnSite& site = g_NvnSites[k];
        const HosProc* pHeld = __atomic_load_n(&site.pProc, __ATOMIC_ACQUIRE);
        if (pHeld == nullptr) {
            const HosProc* pNone = nullptr;
            // (a slot is claimed by its proc; its lr is written before the claim is seen: the writer reads both)
            if (!__atomic_compare_exchange_n(&site.pProc, &pNone, pProc, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                pHeld = pNone;
            } else {
                __atomic_store_n(&site.lr, lr, __ATOMIC_RELEASE);
                pHeld = pProc;
                __atomic_fetch_add(&site.calls, 1, __ATOMIC_RELAXED);
                return 0;
            }
        }
        if (pHeld == pProc && __atomic_load_n(&site.lr, __ATOMIC_ACQUIRE) == lr) {
            // (a count, not exact: a load and a store, so that a hot site costs no locked add)
            __atomic_store_n(&site.calls, __atomic_load_n(&site.calls, __ATOMIC_RELAXED) + 1, __ATOMIC_RELAXED);
            return 0;
        }
    }
    __atomic_fetch_add(&g_NvnDropped, 1, __ATOMIC_RELAXED);
    return 0;
}

// (nvn_calls.tsv: "<return address>\t<proc>\t<calls>" a line, the address in hex, 0 for libs' and the host's calls)
void WriteNvnCalls() {
    FILE* pFile = std::fopen(g_NvnPartPath, "w");
    if (pFile == nullptr) {
        return;
    }
    std::fprintf(pFile, "# lr\tproc\tcalls (libs/src/ounce/ounce_Coverage.cpp); dropped %llu\n",
                 static_cast<unsigned long long>(__atomic_load_n(&g_NvnDropped, __ATOMIC_RELAXED)));
    for (const NvnSite& site : g_NvnSites) {
        const HosProc* pProc = __atomic_load_n(&site.pProc, __ATOMIC_ACQUIRE);
        const uint64_t calls = __atomic_load_n(&site.calls, __ATOMIC_RELAXED);
        if (pProc != nullptr && calls != 0) {
            std::fprintf(pFile, "%llx\t%s\t%llu\n", static_cast<unsigned long long>(__atomic_load_n(&site.lr, __ATOMIC_ACQUIRE)),
                         pProc->name, static_cast<unsigned long long>(calls));
        }
    }
    if (std::fclose(pFile) == 0) {
        std::rename(g_NvnPartPath, g_NvnPath);
    }
}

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
    WriteNvnCalls();
    pthread_mutex_unlock(&g_Mutex);
}

// (the run folder is the game's working directory at its start: ounce run starts it there)
[[gnu::constructor]] void Start() {
    if (getcwd(g_Path, sizeof(g_Path) - 32) == nullptr) {
        std::strcpy(g_Path, ".");
    }
    std::strcat(g_Path, "/coverage.profraw");
    std::snprintf(g_PartPath, sizeof(g_PartPath), "%s.part", g_Path);
    std::snprintf(g_NvnPath, sizeof(g_NvnPath), "%.*snvn_calls.tsv", static_cast<int>(std::strlen(g_Path) - std::strlen("coverage.profraw")), g_Path);
    std::snprintf(g_NvnPartPath, sizeof(g_NvnPartPath), "%s.part", g_NvnPath);
    // (before the game asks for its procs: the proc table then hands out the counted entries, runtime/nvn_native.c)
    hos_proc_hook = CountNvnCall;
    std::atexit(Write);
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            Write();
        }
    }).detach();
}

}  // namespace
