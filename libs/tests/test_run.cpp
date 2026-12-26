// A run of the game from outside it: the folders and the saves, the mods, the picture's size, the notice of little memory, a
// scenario, the numbers of a benchmark and the dumps of ounce statecmp
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <unistd.h>
#include <vector>

#include "child_process.h"
#include "guest/guest_Context.h"
#include "guest/guest_Memory.h"
#include "host/host_File.h"
#include "host/host_Thread.h"
#include "ounce/ounce_DrawTime.h"
#include "ounce/ounce_Picture.h"
#include "settings_table.h"
#include "src/ounce/ounce_Bench.h"
#include "src/ounce/ounce_GameFolder.h"
#include "src/ounce/ounce_MemoryNotice.h"
#include "src/ounce/ounce_Mods.h"
#include "src/ounce/ounce_Scenario.h"
#include "src/ounce/ounce_Scene.h"
#include "test_harness.h"
#include "vk_address_map.h"

extern "C" {   // (C)
#include "../../third_party/a64-kit/rt/a64.h"
}

using namespace ounce;
namespace stdfs = std::filesystem;

static std::string g_Folder;

extern "C" {
alignas(16) uint8_t hos_image_mem[0x1000];
extern const uint64_t hos_image_base = 0x80000000, hos_image_end = 0x80001000, hos_program_id = 0x0123456789abcdef;
void hos_statecmp_enter(guest::Context* pContext, uint64_t entry);
void hos_statecmp_leave(guest::Context* pContext, uint64_t entry);
/// (one function of the game's)
uint64_t a64_guest_of(uint64_t value) { return value == 0x123456789 ? 0x80000500 : value; }
}
namespace vk {
void SetShotsAnchor() {}
void TakeShot(std::string) {}
}  // namespace vk

static uint64_t g_Pool[4] = {1, 2, 3, 4};   ///< (behind a Vulkan mapping)
size_t vk::ListMappedRanges(std::span<AddressRange> out) {
    if (!out.empty()) out[0] = {0x5000000000, reinterpret_cast<uint64_t>(g_Pool), sizeof(g_Pool), true};
    return 1;
}
size_t vk::ListAddressRanges(std::span<AddressRange> out) { return ListMappedRanges(out); }

namespace {

void Put(const std::string& path, const char* pText) {
    stdfs::create_directories(stdfs::path(path).parent_path());
    std::ofstream(path) << pText;
}
bool Has(const std::string& path) { return stdfs::exists(path); }

void TestMods() {
    const std::string mods = g_Folder + "/mods", outside = g_Folder + "/outside.txt";
    Put(outside, "outside");
    Put(mods + "/01-first/romfs/UI/A.bin", "1");
    Put(mods + "/01-first/romfs/UI/Deep/c.bin", "ccc");
    Put(mods + "/01-first/exefs/x.ips", "");
    Put(mods + "/contents/0100/Second/romfs/ui/a.bin", "22");
    Put(mods + "/contents/0100/Second/romfs/UI/Layout.pack.rsizetable.zs", "s");
    Put(mods + "/-off/romfs/UI/off.bin", "");
    Put(mods + "/_off/romfs/UI/off.bin", "");
    // Links: to files they count; to folders not, which would lead round in circles or over the whole disk
    const std::string first = mods + "/01-first/romfs";
    stdfs::create_directory_symlink(".", first + "/up1");
    stdfs::create_directory_symlink("..", first + "/UI/up2");
    stdfs::create_symlink(outside, first + "/UI/link.bin");
    stdfs::create_directories(mods + "/03-all");
    stdfs::create_directory_symlink("/", mods + "/03-all/romfs");
    Mods loaded;
    NN_TEST_CHECK(loaded.Load(mods) == 3 && loaded.GetEntryCount() == 6);   // (UI, a.bin, Deep, c.bin, link.bin, the table)
    char path[host::kPathMax];
    NN_TEST_CHECK(loaded.FindFile("UI/a.bin", path, sizeof(path)) && mods + "/contents/0100/Second/romfs/ui/a.bin" == path);   // (the last one's)
    NN_TEST_CHECK(loaded.FindFile("ui/deep/C.BIN", path, sizeof(path)) && !loaded.FindFile("UI/Deep", path, sizeof(path)) && !loaded.FindFile("UI/off.bin", path, sizeof(path)));
    NN_TEST_CHECK(RunInChild([&] { loaded.FindFile("UI/a.bin", path, 10); }).HasSaid("a path is too long"));
    const auto list = [&](const char* pFolder) {
        std::string names;
        const bool hasAny = loaded.VisitFolder(
            pFolder, [](void* pContext, const char* pName, bool isFolder, uint64_t size) { *static_cast<std::string*>(pContext) += std::string(pName) + (isFolder ? "/" : ":" + std::to_string(size)) + " "; },
            &names);
        NN_TEST_CHECK(hasAny == !names.empty());
        return names;
    };
    NN_TEST_CHECK(list("UI") == "a.bin:2 Deep/ Layout.pack.rsizetable.zs:1 link.bin:7 " && list("ui/Deep/") == "c.bin:3 " && list("U").empty() && list("Other").empty());
    NN_TEST_CHECK(list("") == "ui/ ");
    Mods none;
    NN_TEST_CHECK(none.Load(g_Folder + "/nothing") == 0 && !none.FindFile("a", path, sizeof(path)) && !none.VisitFolder("", nullptr, nullptr));
}

void TestSaves() {
    // A player's user folder is the data folder, which holds the recording that is being made
    const std::string data = g_Folder + "/data", copy = data + "/oot/rec/new/user", kept = g_Folder + "/kept";
    Put(data + "/save/0100/u1/progress.sav", std::string(200000, 's').c_str());
    Put(data + "/cache/0100/0/c.bin", "c");
    stdfs::create_directories(data + "/temp/0100");
    Put(data + "/oot/rec/old/user/save/x", "x");
    Put(copy + "/stale.txt", "");
    Put(kept + "/mine.txt", "");
    stdfs::create_directory_symlink(kept, copy + "/link");
    for (int i = 0; i < 2; ++i) {   // (again over one that is there: still one level deep)
        NN_TEST_CHECK(CopySaves(data, copy));
        NN_TEST_CHECK(stdfs::file_size(copy + "/save/0100/u1/progress.sav") == 200000 && Has(copy + "/cache/0100/0/c.bin") && Has(copy + "/temp/0100"));
        NN_TEST_CHECK(!Has(copy + "/oot") && !Has(copy + "/stale.txt") && !Has(copy + "/link") && Has(kept + "/mine.txt"));
    }
    stdfs::create_directories(g_Folder + "/bare/save");
    NN_TEST_CHECK(CopySaves(g_Folder + "/bare", g_Folder + "/bare_copy") && Has(g_Folder + "/bare_copy/save") && !Has(g_Folder + "/bare_copy/temp"));
    NN_TEST_CHECK(!CopySaves(data, g_Folder + "/outside.txt/x"));

    // A copy onto the saves, into them or over a folder that has them: refused, and all is as it was
    const std::string live = g_Folder + "/live/user", progress = live + "/save/0100/progress.sav";
    Put(progress, "mine"), Put(live + "/other.txt", "");
    stdfs::create_directory_symlink(live, g_Folder + "/alias");
    stdfs::create_directory_symlink(g_Folder + "/live", g_Folder + "/live_alias");
    for (const std::string& to : {live, live + "/save", live + "/save/0100/user", live + "/save/new", g_Folder + "/live", g_Folder + "/live/./user", g_Folder + "/live_alias/user", g_Folder + "/alias/save/x"}) {
        NN_TEST_CHECK(!CopySaves(live, to) && stdfs::file_size(progress) == 4 && Has(live + "/other.txt") && !Has(live + "/save/new") && !Has(live + "/save/save"));
        NN_TEST_CHECK(!CopySaves(g_Folder + "/alias", to) && stdfs::file_size(progress) == 4 && !Has(live + "/save/x"));
    }
    // The saves elsewhere, behind a link in the user folder
    stdfs::create_directories(g_Folder + "/linked");
    stdfs::create_directory_symlink(live + "/save", g_Folder + "/linked/save");
    NN_TEST_CHECK(!CopySaves(g_Folder + "/linked", live) && stdfs::file_size(progress) == 4);
    NN_TEST_CHECK(CopySaves(g_Folder + "/linked", g_Folder + "/linked_copy") && stdfs::file_size(g_Folder + "/linked_copy/save/0100/progress.sav") == 4);
    // As input.record names it: the game folder itself
    const std::string recorded = g_Folder + "/live";
    ounce_test::g_Values[SET_INPUT_RECORD].pText = recorded.c_str();
    RecordSaves(live);
    NN_TEST_CHECK(stdfs::file_size(progress) == 4);
    ounce_test::g_Values[SET_INPUT_RECORD].pText = "";
    // Two links that lead back up are left out, and it is said that not all is there; a folder that cannot be read is not all either
    const std::string round = g_Folder + "/round";
    Put(round + "/save/0100/a.sav", "a");
    stdfs::create_directory_symlink("..", round + "/save/0100/up1"), stdfs::create_directory_symlink("../..", round + "/save/0100/up2");
    NN_TEST_CHECK(!CopySaves(round, g_Folder + "/round_copy") && Has(g_Folder + "/round_copy/save/0100/a.sav") && !Has(g_Folder + "/round_copy/save/0100/up1"));
    stdfs::remove(round + "/save/0100/up1"), stdfs::remove(round + "/save/0100/up2");
    NN_TEST_CHECK(CopySaves(round, g_Folder + "/round_copy") && !CopySaves(g_Folder + "/nowhere", g_Folder + "/nowhere_copy"));
    if (geteuid() != 0) {
        stdfs::permissions(round + "/save/0100", stdfs::perms::none);
        NN_TEST_CHECK(!CopySaves(round, g_Folder + "/round_copy"));
        stdfs::permissions(round + "/save/0100", stdfs::perms::owner_all);
        // A copy from before that cannot be removed: no copy over it
        stdfs::permissions(g_Folder + "/round_copy/save", stdfs::perms::owner_read | stdfs::perms::owner_exec);
        NN_TEST_CHECK(!CopySaves(round, g_Folder + "/round_copy") && !Has(g_Folder + "/round_copy/save/0100/a.sav"));
        stdfs::permissions(g_Folder + "/round_copy/save", stdfs::perms::owner_all);
    }

    char program[] = "game", image[] = "image.bin", rom[] = "--romfs", romFolder[] = "r", user[] = "--user";
    const std::string userFolder = g_Folder + "/user";
    std::string userValue = userFolder;
    char* arguments[] = {program, image, rom, romFolder, user, userValue.data()};
    GameFiles files;
    NN_TEST_CHECK(files.Find(6, arguments) && files.image == "image.bin" && files.romFolder == "r" && files.userFolder == userFolder && Has(userFolder));
    NN_TEST_CHECK(!GameFiles().Find(1, arguments));   // (no image.bin lies beside the test)
}

void TestPicture() {
    const auto is = [](const PictureShape& shape, PixelSize picture, PixelSize scene, float ratio, float squeeze) {
        return shape.picture == picture && shape.scene == scene && std::abs(shape.ratio - ratio) < 1e-4f && std::abs(shape.squeeze - squeeze) < 1e-4f &&
               std::abs(shape.margin - (squeeze == 0 ? 0 : (1 - squeeze) / 2)) < 1e-4f;
    };
    NN_TEST_CHECK(is(PictureShape::ForScreen(1.3333, 1440), {1920, 1440}, {1440, 1080}, 1.3333f, 1));   // 4:3
    NN_TEST_CHECK(is(PictureShape::ForScreen(1.6, 1440), {2304, 1440}, {1728, 1080}, 1.6f, 1));
    NN_TEST_CHECK(is(PictureShape::ForScreen(1.25, 1440), {1800, 1440}, {1352, 1080}, 1.25f, 1));
    NN_TEST_CHECK(is(PictureShape::ForScreen(1.1, 1440), {1800, 1440}, {1352, 1080}, 1.25f, 1));   // (kept at 5:4)
    NN_TEST_CHECK(is(PictureShape::ForScreen(1.3333, 2160), {2880, 2160}, {2160, 1620}, 1.3333f, 1));
    NN_TEST_CHECK(is(PictureShape::ForScreen(2.3889, 1440), {3440, 1440}, {2584, 1080}, 2.3889f, 0.7442f));
    NN_TEST_CHECK(is(PictureShape::ForScreen(3.5556, 1440), {5120, 1440}, {3840, 1080}, 3.5556f, 0.5f));
    NN_TEST_CHECK(is(PictureShape::ForScreen(3.5556, 2160), {5400, 1520}, {4048, 1140}, 3.5526f, 0.5004f));   // (no more pixels than 3840 x 2160's)
    for (const double ratio : {0.0, 0.5, 1.0, 1.7778}) NN_TEST_CHECK(is(PictureShape::ForScreen(ratio, 1440), {0, 0}, {0, 0}, 0, 0));
    NN_TEST_CHECK(PictureShape::ForWindow({1280, 720}, {2560, 1440}).picture == PixelSize(2560, 1440) && PictureShape::ForWindow({1280, 720}, {2560, 1440}).scene == PixelSize(1920, 1080));
    NN_TEST_CHECK(PictureShape::ForWindow({1280, 720}, {}).picture == PixelSize(1920, 1080) && PictureShape::ForWindow({3000, 700}, {1920, 1080}).picture == PixelSize(3000, 1080));
    NN_TEST_CHECK(PictureShape::ForWindow({1280, 720}, {7680, 4320}).picture == PixelSize(3840, 2160));
}

void TestMemoryNotice() {
    NN_TEST_CHECK(GetMemoryNotice(8192, 0).find("8.0 GB of memory and 0.0 GB of swap") != std::string::npos && !GetMemoryNotice(8192, 2047).empty() && !GetMemoryNotice(10239, 0).empty());
    NN_TEST_CHECK(GetMemoryNotice(8192, 2048).empty() && GetMemoryNotice(16384, 0).empty() && GetMemoryNotice(10240, 0).empty());
}

void TestBench() {
    const auto is = [](const char* pText, int frames, int ready, int gpu, bool needsPlay) {
        const BenchRequest request = BenchRequest::Parse(pText);
        return request.frames == frames && request.readyFrames == ready && request.gpuFrames == gpu && request.needsPlay == needsPlay;
    };
    NN_TEST_CHECK(is("", 0, 60, -1, true) && is("600", 600, 60, -1, true) && is("600,120", 600, 120, -1, true) && is("600,120,0,noplay", 600, 120, 0, false));
    NN_TEST_CHECK(is("100,10,200", 100, 10, 92, true) && is("4,10,3", 4, 10, 0, true) && is("-5", 0, 60, -1, true));
    ReadyCount ready;
    for (int i = 0; i < 59; ++i) NN_TEST_CHECK(!ready.Add(true, 60));
    NN_TEST_CHECK(ready.Add(true, 60) && !ready.Add(false, 60) && !ready.Add(true, 60));
    std::vector<double> frames;
    for (int i = 100; i > 0; --i) frames.push_back(i);
    const FrameSummary summary = FrameSummary::Of(frames), one = FrameSummary::Of({7});
    NN_TEST_CHECK(summary.total == 5050 && summary.mean == 50.5 && summary.median == 51 && summary.p99 == 100 && summary.most == 100);
    NN_TEST_CHECK(one.median == 7 && one.p99 == 7 && one.mean == 7 && FrameSummary::Of({}).total == 0);
    const auto count = [](std::vector<double> steps) { return CountOffSteps(steps); };
    NN_TEST_CHECK(count({1, 1, 2, 0, 1, 1, 1, 1}) == 0 && count({1, 1.5, 0.5, 1}) == 2 && count({1, 0, 1, 1, 1}) == 3 && count({1, 2, 1, 1}) == 2 && count({1, 1, 1}) == 0);

    const auto spin = [] {
        volatile unsigned value = 0;
        for (int i = 0; i < 20000000; ++i) value = value + 1;
    };
    BeginDrawTime(), spin(), EndDrawTime();
    NN_TEST_CHECK(GetDrawTimeNs(host::CurrentThreadId()) == 0);
    BeginDrawTime();
    MeasureDrawTime();
    EndDrawTime();   // (begun before)
    const s64 before = host::CurrentThreadCpuNs();
    BeginDrawTime(), BeginDrawTime(), spin(), EndDrawTime(), spin(), EndDrawTime();
    const s64 spent = host::CurrentThreadCpuNs() - before, drawn = GetDrawTimeNs(host::CurrentThreadId());
    NN_TEST_CHECK(drawn > spent * 9 / 10 && drawn <= spent && drawn > 0);
}

// ---- scenarios ----

/// Runs a script, a present at a time
struct Play {
    explicit Play(const char* pText) {
        ScenarioScript script;
        bad = script.Parse(pText, counts);
        steps = script.steps.size();
        scenario.Start(std::move(script), counts);
    }
    /// The controls after the next presents
    PadState Go(int presents = 1) {
        for (int i = 0; i < presents; ++i) world.present += 1, scenario.Advance(world);
        PadState state;
        scenario.Apply(&state);
        return state;
    }
    bool IsDone() const { return scenario.GetDonePresent() >= 0; }

    VfxCounts counts;
    Scenario scenario;
    Scenario::World world{.present = -1, .isInPlay = false, .isSettled = false, .frozenFrames = -1};
    int bad = 0;
    size_t steps = 0;
};

void TestScript() {
    VfxCounts counts;
    const auto count = [&](const std::string& text) { return ScenarioScript().Parse(text, counts); };
    NN_TEST_CHECK(count("# nothing\n\n  \t\r\nwait 5 # five\r\npress A+LS 3\nteleport 1 2 3\nlog any text at all") == 0);
    for (const char* pBad : {"wait", "wait -1", "wait 5 5", "wait x", "press", "press Q", "press A+", "press A 0", "hold A 5", "release", "stick M 0 0", "stick L 0", "stick L 2 0", "stick L 0 0 0",
                             "repeat 0", "end", "repeat 2", "mark 1", "assert particles > ", "assert dust > 1", "assert particles => 1", "assert particles[] > 1", "assert particles[a > 1",
                             "assert particles[a]b > 1", "effects on", "anchor 1", "code", "code mine", "wait_until", "wait_until dark", "wait_until frozen", "wait_until in_play 0"}) {
        if (count(pBad) != 1) std::fprintf(stderr, "understood: %s\n", pBad), NN_TEST_CHECK(false);
    }
    std::string deep;
    for (int i = 0; i < 8; ++i) deep += "repeat 1\n";
    for (int i = 0; i < 8; ++i) deep += "end\n";
    NN_TEST_CHECK(count(deep) == 0 && count("repeat 1\n" + deep + "end") == 2);
    ScenarioScript script;
    NN_TEST_CHECK(script.Parse("  assert  sets_created[Wpn_Sword]  >=  -3  \nstick R -1 0.5 7", counts) == 0 && script.steps.size() == 2 && script.steps[0].n == -3 && script.steps[0].watched > 0);
    NN_TEST_CHECK(script.steps[1].isRight && script.steps[1].x == -1 && script.steps[1].y == 0.5f && script.steps[1].n == 7 && script.steps[0].text == "assert  sets_created[Wpn_Sword]  >=  -3");
}

void TestScenario() {
    {   // Without a command the devices are the player's
        PadState state{.buttons = 4};
        Scenario empty;
        empty.Start({}, GetVfxCounts());
        NN_TEST_CHECK(!empty.Read(&state) && state.buttons == 4);
    }
    constexpr uint64_t kA = 1, kB = 2;
    {   // Buttons and sticks, by presents
        Play play("press A 2\nhold B\nstick L 1 -1 2\nstick R 0 0.5\nwait 1\nrelease all");
        NN_TEST_CHECK(play.bad == 0 && play.Go().buttons == kA && play.Go().buttons == kA && play.Go().buttons == 0);   // (let go for a present)
        PadState state = play.Go();
        NN_TEST_CHECK(state.buttons == kB && state.sticks[0] == 32767 && state.sticks[1] == -32767);
        play.Go();
        state = play.Go();
        NN_TEST_CHECK(state.buttons == kB && state.sticks[0] == 0 && state.sticks[3] == 16383 && !play.IsDone());
        NN_TEST_CHECK(play.Go() == PadState{} && play.IsDone() && play.Go(5) == PadState{});
    }
    {   // Waiting for the scene
        Play play("wait_until in_play 3\nwait_until settled\nwait_until frozen 2\nhold A");
        play.world.isInPlay = true;
        play.Go(2);
        play.world.isInPlay = false;
        play.Go();
        play.world.isInPlay = true;
        play.Go(2);
        play.world.isSettled = play.world.frozenFrames = 0;
        NN_TEST_CHECK(!play.IsDone());
        play.Go();   // (three in a row)
        play.world.isSettled = true;
        play.Go();
        play.world.frozenFrames = 1;
        NN_TEST_CHECK(play.Go().buttons == 0);
        play.world.frozenFrames = 2;
        NN_TEST_CHECK(play.Go().buttons == kA && play.scenario.GetFailed() == 0);
        Play late("wait_until frozen 2");
        late.world.frozenFrames = 3;
        late.Go();
        NN_TEST_CHECK(late.IsDone() && late.scenario.GetFailed() == 1);
    }
    {   // Loops in loops, and what they count
        Play play("repeat 3\nrepeat 2\npress A 1\nend\nassert particles[Dust] == 0\nend\nmark\nwait 1\nassert particles > 4\nassert particles[Dust] == 2\nassert stripes != 0");
        play.counts.Add(VfxCount::Particles, 9, "Smoke");
        play.Go(12);
        NN_TEST_CHECK(!play.IsDone() && play.scenario.GetHeld() == 2);
        play.Go();
        play.counts.Add(VfxCount::Particles, 2, "Dust_Small"), play.counts.Add(VfxCount::Particles, 3, nullptr), play.counts.Add(VfxCount::Particles, 1, "Dus");
        play.Go();
        NN_TEST_CHECK(play.IsDone() && play.scenario.GetHeld() == 5 && play.scenario.GetFailed() == 1);
    }
    {   // The game's own commands: answered, refused, never taken, and an answer that comes too late for one is not the next one's
        Play play("time 12\nwarp x\nlost\nslow\nnext\nhold A");
        char text[32];
        NN_TEST_CHECK(play.scenario.HasGameCommand("war") && !play.scenario.HasGameCommand("hold") && !play.scenario.TakeGameCommand(text, sizeof(text)));
        play.Go(5);
        NN_TEST_CHECK(play.scenario.TakeGameCommand(text, sizeof(text)) && std::strcmp(text, "time 12") == 0 && !play.scenario.TakeGameCommand(text, sizeof(text)));
        play.scenario.AnswerGameCommand(true, "done");
        play.Go();
        NN_TEST_CHECK(play.scenario.TakeGameCommand(text, sizeof(text)) && std::strcmp(text, "warp x") == 0);
        play.scenario.AnswerGameCommand(false, "no");
        play.Go();
        NN_TEST_CHECK(play.scenario.GetFailed() == 1);
        play.Go(600);
        NN_TEST_CHECK(play.scenario.GetFailed() == 2 && play.scenario.TakeGameCommand(text, sizeof(text)) && std::strcmp(text, "slow") == 0);
        play.Go(600);
        NN_TEST_CHECK(play.scenario.GetFailed() == 3);
        play.scenario.AnswerGameCommand(false, "too late");
        play.Go();
        NN_TEST_CHECK(play.scenario.GetFailed() == 3 && play.scenario.TakeGameCommand(text, sizeof(text)) && std::strcmp(text, "next") == 0);
        play.scenario.AnswerGameCommand(true, "");
        NN_TEST_CHECK(play.Go().buttons == kA && play.IsDone());
    }
}

/// The game's own scenarios are understood
void TestScenarioFiles(const char* pFolder) {
    int files = 0;
    for (const auto& entry : stdfs::directory_iterator(pFolder)) {
        std::ifstream in(entry.path());
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        VfxCounts counts;
        ScenarioScript script;
        NN_TEST_CHECK(script.Parse(text, counts) == 0 && !script.steps.empty());
        ++files;
    }
    NN_TEST_CHECK(files > 10);
}

// ---- ounce statecmp ----

void TestStateCompare() {
    guest::GetMemory().Initialize(hos_image_end);
    auto* pObjects = reinterpret_cast<uint64_t*>(guest::GetMemory().AllocateSystem(0x100, 0x100));
    const auto address = reinterpret_cast<uint64_t>(pObjects);
    const auto hex = [](uint64_t value) {
        char text[32];
        std::snprintf(text, sizeof(text), "%#llx", static_cast<unsigned long long>(value));
        return std::string(text);
    };
    const std::string file = g_Folder + "/calls.txt";
    ounce_test::g_Values[SET_DBG_STATECMP_OUT].pText = file.c_str();
    const auto run = [&](const char* pSpec, const std::function<void()>& calls) {
        return RunInChild([&] {
            ounce_test::g_Values[SET_DBG_STATECMP].pText = pSpec;
            calls();
        });
    };
    // Two calls, one in the other: the inner one ends first. Its object leads to another, that to the pool and back to the first
    const ChildEnd end = run("calls 2; follow 2 0x10;obj x0,0x10 0x18;obj ret 8;obj x7 8", [&] {
        guest::Context context{};
        context.x[0] = address, context.x[30] = 0x80000100;
        pObjects[2] = address + 0x40;
        pObjects[8] = 0xAB, pObjects[9] = address + 0x80, pObjects[10] = 0x123456789;
        pObjects[16] = reinterpret_cast<uint64_t>(g_Pool + 1), pObjects[17] = address + 0x40;
        hos_statecmp_enter(&context, 0x80000200);
        guest::Context inner = context;
        hos_statecmp_enter(&inner, 0x80000300);
        inner.x[0] = 5;
        hos_statecmp_leave(&inner, 0x80000300);
        context.x[0] = reinterpret_cast<uint64_t>(hos_image_mem);
        hos_statecmp_leave(&context, 0x80000200);
        hos_statecmp_enter(&context, 0x80000200), hos_statecmp_leave(&context, 0x80000200);   // (past the two)
    });
    std::ifstream in(file);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const auto has = [&](const std::string& part) {
        if (text.find(part) == std::string::npos) std::fprintf(stderr, "not in the dump: %s", part.c_str());
        return text.find(part) != std::string::npos;
    };
    NN_TEST_CHECK(end.HasExited(0) && text.starts_with("call 2 0x80000300 0 0x80000100\n") && has("end\ncall 1 0x80000200 0 0x80000100\n") && text.find("call 3") == text.npos && text.ends_with("end\n"));
    NN_TEST_CHECK(has("range address 0x5000000000 0x20\n"));
    NN_TEST_CHECK(has("range gpu " + hex(reinterpret_cast<uint64_t>(g_Pool)) + " 0x20\n") && has("range image " + hex(reinterpret_cast<uint64_t>(hos_image_mem)) + " 0x1000\n"));
    NN_TEST_CHECK(has("arg 0 " + hex(address) + "\narg 1 0\n") && has("ret 0x5\n") && has("ret " + hex(reinterpret_cast<uint64_t>(hos_image_mem)) + "\n"));
    NN_TEST_CHECK(has("obj x0,0x10 " + hex(address + 0x40) + " 0x18 ab00000000000000") && has("obj x0,0x10+0x8-> " + hex(address + 0x80) + " 0x10 "));
    NN_TEST_CHECK(has("obj x0,0x10+0x8->+0x0-> " + hex(reinterpret_cast<uint64_t>(g_Pool + 1)) + " 0x10 02000000000000000300000000000000\n") && has("obj ret "));
    NN_TEST_CHECK(has("code 0x123456789 0x80000500\n") && text.find("obj x7") == text.npos && text.find("->+0x8->") == text.npos);   // (each object once)
    NN_TEST_CHECK(run("obj x0 8", [] {
        guest::Context context{};
        hos_statecmp_enter(&context, 1), hos_statecmp_leave(&context, 2);
    }).HasSaid("which was not the thread's last call"));
    for (const char* pBad : {"calls", "calls x", "obj x8 8", "obj y 8", "obj x0", "obj x0,", "follow 1", "obj x0 8 8", "all"}) {
        const ChildEnd stopped = run(pBad, [&] {
            guest::Context context{};
            hos_statecmp_enter(&context, 1);
        });
        NN_TEST_CHECK(!stopped.HasExited(0) && stopped.HasSaid("statecmp: debug.statecmp:"));
    }
}

}  // namespace

int main(int argumentCount, char** ppArguments) {
    ounce_test::RegisterSettings();
    char folder[] = "/tmp/test_run.XXXXXX";
    if (argumentCount != 2 || !mkdtemp(folder)) return 1;
    g_Folder = folder;
    TestMods();
    TestSaves();
    TestPicture();
    TestMemoryNotice();
    TestBench();
    TestScript();
    TestScenario();
    TestScenarioFiles(ppArguments[1]);
    TestStateCompare();
    stdfs::remove_all(g_Folder);
    if (nn::test::g_Failures == 0) std::printf("test_run: all passed\n");
    return nn::test::g_Failures != 0;
}
