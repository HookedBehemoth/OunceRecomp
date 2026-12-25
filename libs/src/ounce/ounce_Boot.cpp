// The process's start. What rtld and nn::init::Start do on the console is done here: the program is put into its memory and
// relocated, a thread of the PC's becomes the guest's main thread, and the game's own start runs on it.
//
//   <the game's exe> [image.bin] [--romfs <dir>] [--user <dir>] [--options <file>] [--set <key>=<value>]...
//   (the settings: libs/include/ounce/ounce_Settings.h)
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "game_hooks.h"
#include "guest/guest_CodePointers.h"
#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "hos.h"
#include "host/host_Crash.h"
#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "host/media/host_Window.h"
#include "nn/fs/fs_HostFiles.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_CallStatistics.h"
#include "ounce_GameFolder.h"
#include "ounce_HostStart.h"
#include "ounce_MemoryNotice.h"
#include "ounce_Mods.h"
#include "ounce_Scene.h"
#include "ounce_Version.h"
#include "vk_api.h"

/// What the lift writes into the build (gen/hos_image.ll): what main.npdm says of the main thread, each module's DT_INIT in the
/// order of rtld, and the SDK's functions that the start calls
extern "C" {
extern const uint64_t hos_main_stack_size;
extern const int hos_module_count;
extern const guest::Code hos_module_init[];
extern const char* const hos_module_name[];
extern const guest::Code hos_entry_nninitStartup, hos_entry_nnMain, hos_entry_init_libc0, hos_entry_init_libc1, hos_entry_init_libc2, hos_entry_nnosInitialize;
}

namespace ounce {

namespace {

using host::GetSettings;

/// Calls of the guest's functions from the top of the main thread's stack
class MainThread {
public:
    MainThread() : m_Thread(*guest::Thread::BecomeMain(hos_main_stack_size)), m_Context(*guest::Thread::CurrentContext()), m_Stack(m_Context.x[31]) {}

    guest::Thread& Get() { return m_Thread; }
    void Call(guest::Code function, const char* pName, uint64_t argument = 0) {
        if (!function) hos_fatal(&m_Context, "%s: the image has no such function", pName);
        host::Log("boot: %s (%#llx)", pName, static_cast<unsigned long long>(a64_guest_of(reinterpret_cast<uint64_t>(function))));
        m_Context.x[0] = argument, m_Context.x[1] = 0;
        m_Context.x[30] = 0, m_Context.x[31] = m_Stack;
        function(&m_Context);
    }

private:
    guest::Thread& m_Thread;
    guest::Context& m_Context;
    uint64_t m_Stack;
};

/// The program's bytes into the memory that the executable has for them. False: it is not the one that was lifted
bool LoadImage(const std::string& path) {
    const std::span image(reinterpret_cast<std::byte*>(hos_image_mem), hos_image_end - hos_image_base);
    host::Result<host::File> file = host::File::Open(path.c_str(), host::OpenMode::Read);
    if (!file) {
        host::Log("cannot open %s: %s", path.c_str(), host::GetErrorText(file.GetError()));
        return false;
    }
    const int64_t size = file->GetSize(), read = size == static_cast<int64_t>(image.size()) ? file->ReadAt(image, 0) : 0;
    if (read == static_cast<int64_t>(image.size())) return true;
    host::Log("%s: %lld bytes (read %lld), the lifted code expects %#zx: lift and image do not match", path.c_str(), static_cast<long long>(size), static_cast<long long>(read), image.size());
    return false;
}

void SetUpFiles(const GameFiles& files) {
    LoadMods();
    nn::fs::SetHostFiles({
        .pRomFolder = files.romFolder.empty() ? nullptr : files.romFolder.c_str(),
        .pUserFolder = files.userFolder.c_str(),
        .findModFile = [](const char* pPath, char* pOut, size_t capacity) { return GetMods().FindFile(pPath, pOut, capacity) || game_romfs_file(ToLower(pPath).c_str(), pOut, capacity) != 0; },
        .visitModFolder = [](const char* pPath, void (*add)(void*, const char*, bool, u64), void* pContext) { return GetMods().VisitFolder(pPath, add, pContext); },
        .onRead = [] { GetScene().OnFileRead(); },
    });
}

/// nn::init::Start's order, with rtld's part of it done here. The modules' DT_FINI are not needed: nnMain does not come back to an
/// unloading. nninitInitializeSdkModule, which only opens the SDK's services, is left out: the host stands in for each of them
void RunGame() {
    MainThread thread;
    host::media::GetWindow().Start();   // (the renderer, before any code of the game's)
    game_boot();
    thread.Call(hos_entry_init_libc0, "_init_libc0");
    thread.Call(hos_entry_nnosInitialize, "nnosInitialize", static_cast<uint64_t>(thread.Get().GetHandle()));   // (and no program arguments)
    thread.Get().AdoptType();
    thread.Call(hos_entry_init_libc1, "_init_libc1");
    thread.Call(hos_entry_nninitStartup, "nninitStartup");
    thread.Call(hos_entry_init_libc2, "_init_libc2");
    for (int i = 0; i < hos_module_count; ++i) thread.Call(hos_module_init[i], (std::string(hos_module_name[i]) + " DT_INIT").c_str());
    thread.Call(hos_entry_nnMain, "nnMain");
    host::Log("nnMain returned");
}

struct Start {
    int argumentCount;
    char** ppArguments;
    bool isUnrandomized;   ///< the process has no address randomization (mem.fixed)
};
constinit Start s_Start{};

/// The process's exit code
int RunGameThread() {
    OpenLogFile();
    host::Log("runtime %s", GetVersion());   // (the log's first line: which build a report comes from)
    GetSettings().Report();
    static GameFiles s_Files;
    if (!s_Files.Find(s_Start.argumentCount, s_Start.ppArguments)) {
        std::fprintf(stderr, "usage: %s [image.bin] [--romfs <dir>] [--user <dir>] [--options <file>] [--set <key>=<value>]... [--list-settings] | --precompile\n", s_Start.ppArguments[0]);
        return 2;
    }
    hos_trace = GetSettings().Get(setting::TRACE);
    RecordSaves(s_Files.userFolder);
    host::InstallCrashReport();
    StartCallReport();
    if (!LoadImage(s_Files.image)) return 1;
    guest::Memory& memory = guest::GetMemory();
    memory.Initialize(hos_image_end);
    guest::RelocateImage();
    ChoosePicture();
    memory.AddTotalSize(game_memory_extra());
    host::Log("boot: image %llu MB at %p (orig %#llx), %llu MB of memory for the game", static_cast<unsigned long long>((hos_image_end - hos_image_base) >> 20),
              static_cast<void*>(hos_image_mem), static_cast<unsigned long long>(hos_image_base), static_cast<unsigned long long>(memory.GetTotalSize() >> 20));
    if (GetSettings().Get(setting::FIXED_ADDRESSES)) {
        host::Log("boot: mem.fixed: the guest's memory at fixed addresses (heap %#llx), the process %s", static_cast<unsigned long long>(memory.GetHeap().base),
                  s_Start.isUnrandomized ? "without address randomization" : "randomized (the system refused to turn it off)");
    }
    ShowMemoryNotice();
    SetUpFiles(s_Files);
    RunGame();
    return 0;
}

/// debug.stress: threads that spin until the process ends, a load like another program's: what of a run follows its timing shows
void StartStress() {
    const int64_t count = GetSettings().Get(setting::DBG_STRESS);
    if (count == 0) return;
    const auto spin = [](void*) {
        volatile uint64_t value = 1;
        for (;;) value = value * 6364136223846793005 + 1;
    };
    for (int64_t i = 0; i < count; ++i) host::ThreadRef::Start(spin, nullptr, 0, "stress");
    host::Log("stress: %lld threads spin (debug.stress)", static_cast<long long>(count));
}

int Main(int argumentCount, char** ppArguments) {
    SetUpHost();
    ppArguments = host::GetArguments(&argumentCount, ppArguments);
    std::vector<char*> asGiven(ppArguments, ppArguments + argumentCount);   // (the settings take theirs out)
    asGiven.push_back(nullptr);
    argumentCount = settings_init(argumentCount, ppArguments);
    const bool isUnrandomized = GetSettings().Get(setting::FIXED_ADDRESSES) && host::DisableAddressRandomization(asGiven.data());   // (before any thread starts)
    // The builder's last step: the shader pack beside the executable into its shader caches (libs/src/vk/vk_precompile.cpp)
    if (argumentCount == 2 && std::strcmp(ppArguments[1], "--precompile") == 0) return renderer_precompile();

    // The window is the main thread's, as SDL wants it, and the game runs on one of its own, with the stack that lifted code needs
    using host::media::Window;
    const Window::OpenResult window = host::media::GetWindow().Open();
    if (window == Window::OpenResult::Failed) {
        host::FlushLog();
        return 1;
    }
    StartStress();
    s_Start = {argumentCount, ppArguments, isUnrandomized};
    constexpr size_t kStackSize = size_t{64} << 20;
    const host::ThreadRef game = host::ThreadRef::Start([](void*) { host::ExitProcess(RunGameThread()); }, nullptr, kStackSize, "Game");
    if (!game) {
        std::fprintf(stderr, "cannot start the game's thread\n");
        return 1;
    }
    if (window == Window::OpenResult::Ready) host::media::GetWindow().Run();
    game->Join();
    return 0;
}

}  // namespace

}  // namespace ounce

int main(int argumentCount, char** ppArguments) { return ounce::Main(argumentCount, ppArguments); }
