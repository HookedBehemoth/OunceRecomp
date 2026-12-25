#include "ounce_MemoryNotice.h"

#include <cstdio>

#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Settings.h"
#include "host/media/host_Sdl.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

constexpr uint64_t kNeededMb = 10240;

}  // namespace

std::string GetMemoryNotice(uint64_t memoryMb, uint64_t swapMb) {
    if (memoryMb + swapMb >= kNeededMb) return {};
    char text[512];
    std::snprintf(text, sizeof(text),
                  "This PC has %.1f GB of memory and %.1f GB of swap (the page file on Windows). The game needs about %d GB of the two together; with less it can close by itself "
                  "while it loads.\n\nClose other programs, or add swap (on Windows: let it manage the page file's size), then start the game again. It starts now anyway.",
                  static_cast<double>(memoryMb) / 1024, static_cast<double>(swapMb) / 1024, static_cast<int>(kNeededMb / 1024));
    return text;
}

void ShowMemoryNotice() {
    host::Result<host::MachineMemory> machine = host::GetMachineMemory();
    if (!machine) return;
    const uint64_t memoryMb = machine->ram >> 20, swapMb = machine->swap >> 20;
    const std::string notice = GetMemoryNotice(memoryMb, swapMb);
    if (notice.empty()) {
        host::Log("boot: %llu MB of memory, %llu MB of swap", static_cast<unsigned long long>(memoryMb), static_cast<unsigned long long>(swapMb));
        return;
    }
    host::Log("boot: LOW MEMORY: %llu MB of memory, %llu MB of swap, below the ~%llu MB the game needs", static_cast<unsigned long long>(memoryMb),
              static_cast<unsigned long long>(swapMb), static_cast<unsigned long long>(kNeededMb));
    if (!host::GetSettings().Get(setting::HEADLESS)) host::media::ShowErrorBox("OunceRecomp", notice.c_str());
}

}  // namespace ounce
