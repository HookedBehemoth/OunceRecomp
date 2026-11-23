/* Game-free check of the direct typed Vulkan command ABI (renderer/api/gpu_cmd_api.h + renderer/vk_cmd_api.cpp):
   - every field of GpuCmdApi is covered by GPU_CMD_API_ENTRIES (exact pointer-slot count match);
   - gpu_cmd_api() returns a complete table with zero NULL entries;
   - calling a stubbed entry point exits fatally with code 88 (never silently returns). */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_cmd_api.h"
#include "vk_api.h"

/* Minimal stand-ins for vk_cmd_api.cpp's renderer/os symbols */
extern "C" void os_exit(int code) { _Exit(code); }
namespace hsd {
const MkwVkHost* host = nullptr;
void logf(const char* fmt, ...) { (void)fmt; }
}  // namespace hsd

int main(int argc, char** argv) {
    const GpuCmdApi* api = gpu_cmd_api();
    assert(api != nullptr);

    size_t count = 0;
#define CHECK_ENTRY(name) do { assert(api->name != nullptr); count++; } while (0);
    GPU_CMD_API_ENTRIES(CHECK_ENTRY)
#undef CHECK_ENTRY
    assert(count * sizeof(void (*)(void)) == sizeof(GpuCmdApi));

    if (argc > 1 && strcmp(argv[1], "stub") == 0) {
        api->draw_elements(nullptr, 4, 1, 6, 0, 0, 1, 0x1000);
        return 0; /* unreachable: stub must terminate fatally */
    }
    return 0;
}
