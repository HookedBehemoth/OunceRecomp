// The game's side of a twin run (ounce_Twin.h, docs/twin.md): which calls are sampled (debug.twin), the guest's memory, the log
#include "ounce/ounce_Twin.h"

#include <cstdlib>
#include <cstring>

#include "ounce/ounce_NvnProcs.h"
#include "ounce/ounce_Settings.h"
#include "guest/hos_guest.h"
#include "host/host_Log.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/util/util_BitUtil.h"
#include "vk_MemoryPool.h"
#include "vk_Texture.h"
#include "vk_TextureView.h"
#include "vk_address_map.h"

extern "C" {
void hos_log(const char* fmt, ...);   // (runtime/hos.h)
extern const uint64_t hos_image_base;   // (gen/hos_image.ll: the image's address in the game)
extern volatile int hos_code_game;   // (ounce_Scenario.cpp: this frame runs the game's bodies of debug.orig's functions)
}

namespace ounce {
namespace {

using nn::util::AlignDown;
using nn::util::AlignUp;

constexpr uint64_t kPage = 4096;
constexpr int kPatterns = 32;
constexpr int kRanges = 1024;

/// The host-side fields (docs/twin.md): a field of an argument's object where libs keeps a value of the host's and the
/// game another, which no function of the game's that libs leaves to the game reads. Each with why
struct HostFieldOf {
    const char* pLabel;
    int reg;
    uint32_t offset, size;
    const char* pWhat;
};
constexpr HostFieldOf kHostFields[] = {
    // ui2d::GlyphTexture +0xf0: the game maps the texture's memory there while it plots (ui2d::GlyphTexture::BeginPlots to
    // ui2d::GlyphTexture::EndPlots) and its plot stores the texels through it; libs plots into texels of its own, sent with an
    // NVN copy (docs/direct/terrain-texels.md), and keeps them there. The plot and the unmap are libs' (ui_spine.c)
    {"ui2d::GlyphTexture::Make", 0, 0xf0, 8, "GlyphTexture: the game's mapped texels, libs' own"},
    {"ui2d::GlyphTexture::BeginPlots", 0, 0xf0, 8, "GlyphTexture: the game's mapped texels, libs' own"},
    {"ui2d::GlyphTexture::End", 0, 0xf0, 8, "GlyphTexture: the game's mapped texels, libs' own"},
};

// ---- The GPU (docs/twin.md, "The GPU"): in the child, a side that records a command or makes an NVN proc that reaches the
// GPU fails its sample (twin::RefuseGpu); the getters, the builders' and the state objects' setters, which only read or
// write the guest's own objects, run as they are

/// a proc the child makes as it is: it reads or writes the guest's own objects, and reaches no GPU
bool RunsAsItIs(const char* pName) {
    if (std::strstr(pName, "Initialize") || std::strstr(pName, "Finalize")) return false;
    if (std::strncmp(pName, "nvnMemoryPool", 13) == 0 || std::strncmp(pName, "nvnBuffer", 9) == 0 || std::strncmp(pName, "nvnTexture", 10) == 0) return false;   // (gone: what is left of them the child answers itself)
    static const char* const kParts[] = {"Builder", "Get", "Is"};
    for (const char* pPart : kParts)
        if (std::strstr(pName, pPart)) return true;
    return false;
}

/// a proc that leaves nothing a twin compares, and gives no result: a debugger's (a label, a group, a marker), a mapped
/// range's flush or invalidation. Not made
bool LeavesNothing(const char* pName) {
    return std::strstr(pName, "MappedRange") || std::strstr(pName, "DebugLabel") || std::strstr(pName, "DebugGroup") || std::strstr(pName, "DebugMarker");
}

/// What a memory pool answers the game's body, whose procs of it are gone (the port asks the pool itself): x0 the pool, x0 the
/// answer
bool AnswerForPool(const char* pName, GuestContext* pContext) {
    // (the context's x0: HOS_CTX_X 0, libs/include/guest/hos_guest.h)
    uint64_t& x0 = *reinterpret_cast<uint64_t*>(pContext);
    const auto* pPool = reinterpret_cast<const vk::MemoryPool*>(x0);
    if (std::strcmp(pName, "nvnMemoryPoolGetFlags") == 0) {
        x0 = static_cast<uint32_t>(nn::gfx::MemoryPool::GetFlags(pPool));
    } else if (std::strcmp(pName, "nvnMemoryPoolGetBufferAddress") == 0) {
        x0 = nn::gfx::MemoryPool::GetGpuAddress(pPool);
    } else if (std::strcmp(pName, "nvnMemoryPoolGetSize") == 0) {
        x0 = pPool != nullptr ? pPool->GetSize() : 0;
    } else if (std::strcmp(pName, "nvnMemoryPoolMap") == 0) {
        x0 = pPool != nullptr ? reinterpret_cast<uint64_t>(pPool->GetCpuAddress()) : 0;
    } else {
        return false;
    }
    return true;
}

/// NVN's buffer builder, as the game's body fills one on its stack: only the child's procs read it
struct BufferBuilder {
    const vk::MemoryPool* pPool;
    int64_t offset;
    uint64_t size;
};

/// The same for a buffer, and its making: it takes nothing of the renderer
bool AnswerForBuffer(const char* pName, GuestContext* pContext) {
    uint64_t* x = reinterpret_cast<uint64_t*>(pContext);   // (HOS_CTX_X 0)
    const auto is = [&](const char* pWhat) { return std::strcmp(pName, pWhat) == 0; };
    auto* pBuffer = reinterpret_cast<vk::Buffer*>(x[0]);
    auto* pBuilder = reinterpret_cast<BufferBuilder*>(x[0]);
    if (is("nvnBufferGetAddress")) {
        x[0] = nn::gfx::Buffer::GetAddress(pBuffer);
    } else if (is("nvnBufferMap")) {
        x[0] = reinterpret_cast<uint64_t>(nn::gfx::Buffer::Map(pBuffer));
    } else if (is("nvnBufferBuilderSetDevice")) {
    } else if (is("nvnBufferBuilderSetDefaults")) {
        *pBuilder = {};
    } else if (is("nvnBufferBuilderSetStorage")) {
        *pBuilder = {reinterpret_cast<const vk::MemoryPool*>(x[1]), static_cast<int64_t>(x[2]), x[3]};
    } else if (is("nvnBufferInitialize")) {
        const auto& builder = *reinterpret_cast<const BufferBuilder*>(x[1]);
        pBuffer->Initialize(builder.pPool, builder.offset, builder.size);
        x[0] = 1;
    } else if (is("nvnBufferFinalize")) {
        nn::gfx::Buffer::Finalize(pBuffer);
    } else {
        return false;
    }
    return true;
}

/// The same for a texture view: the game's body fills one on its stack, or in nn::gfx::TextureView
bool AnswerForView(const char* pName, GuestContext* pContext) {
    uint64_t* x = reinterpret_cast<uint64_t*>(pContext);   // (HOS_CTX_X 0)
    const auto is = [&](const char* pWhat) { return std::strcmp(pName, pWhat) == 0; };
    auto* pView = reinterpret_cast<vk::TextureView*>(x[0]);
    const auto argument = [&](int i) { return static_cast<int32_t>(x[i]); };
    const auto out = [&](int i, uint32_t value) { *reinterpret_cast<uint32_t*>(x[i]) = value; };
    const auto channel = [&](int i) { return static_cast<nvn::TextureSwizzle>(x[i]); };
    if (is("nvnTextureViewSetDefaults")) {
        *pView = {};
    } else if (is("nvnTextureViewSetLevels")) {
        pView->SetLevels(argument(1), argument(2));
    } else if (is("nvnTextureViewSetLayers")) {
        pView->SetLayers(argument(1), argument(2));
    } else if (is("nvnTextureViewSetFormat")) {
        pView->SetFormat(static_cast<nvn::Format>(x[1]));
    } else if (is("nvnTextureViewSetTarget")) {
        pView->SetTarget(static_cast<nvn::TextureTarget>(x[1]));
    } else if (is("nvnTextureViewSetSwizzle")) {
        pView->SetSwizzle(channel(1), channel(2), channel(3), channel(4));
    } else if (is("nvnTextureViewSetDepthStencilMode")) {
        pView->SetDepthStencilMode(static_cast<nvn::TextureDepthStencilMode>(x[1]));
    } else if (is("nvnTextureViewGetLevels")) {
        out(1, pView->GetFirstLevel()), out(2, pView->GetLevelCount());
        x[0] = pView->HasLevels();
    } else if (is("nvnTextureViewGetLayers")) {
        out(1, pView->GetFirstLayer()), out(2, pView->GetLayerCount());
        x[0] = pView->HasLayers();
    } else if (is("nvnTextureViewGetFormat")) {
        out(1, static_cast<uint32_t>(pView->GetFormat()));
        x[0] = pView->HasFormat();
    } else if (is("nvnTextureViewGetTarget")) {
        out(1, static_cast<uint32_t>(pView->GetTarget()));
        x[0] = pView->HasTarget();
    } else {
        return false;
    }
    return true;
}

/// NVN's texture builder, as the game's body fills one on its stack: only the child's procs read it
struct TextureBuilder {
    nn::gfx::TextureDesc desc;
    const vk::MemoryPool* pPool;
    int64_t offset;
};
static_assert(sizeof(TextureBuilder) <= 0x80);   // (the room NVN gives one)

/// The same for a texture's description. The setters keep the arguments as they come
bool AnswerForTextureBuilder(const char* pName, GuestContext* pContext) {
    constexpr const char kPrefix[] = "nvnTextureBuilder";
    if (std::strncmp(pName, kPrefix, sizeof kPrefix - 1) != 0) return false;
    pName += sizeof kPrefix - 1;
    uint64_t* x = reinterpret_cast<uint64_t*>(pContext);   // (HOS_CTX_X 0)
    const auto is = [&](const char* pWhat) { return std::strcmp(pName, pWhat) == 0; };
    auto& builder = *reinterpret_cast<TextureBuilder*>(x[0]);
    nn::gfx::TextureDesc& desc = builder.desc;
    const auto word = [&](int i) { return static_cast<uint32_t>(x[i]); };
    if (is("SetDevice")) {
    } else if (is("SetDefaults")) {
        builder = {};
    } else if (is("SetFlags")) {
        desc.flags = static_cast<nvn::TextureFlags>(word(1));
    } else if (is("SetTarget")) {
        desc.target = static_cast<nvn::TextureTarget>(word(1));
    } else if (is("SetWidth")) {
        desc.width = word(1);
    } else if (is("SetHeight")) {
        desc.height = word(1);
    } else if (is("SetDepth")) {
        desc.depth = word(1);
    } else if (is("SetSize2D")) {
        desc.width = word(1), desc.height = word(2), desc.depth = 1;
    } else if (is("SetLevels")) {
        desc.levels = word(1);
    } else if (is("SetFormat")) {
        desc.format = static_cast<nvn::Format>(word(1));
    } else if (is("SetSamples")) {
        desc.samples = word(1);
    } else if (is("SetSwizzle")) {
        for (int i = 0; i < 4; i++) desc.swizzle[i] = static_cast<nvn::TextureSwizzle>(word(i + 1));
    } else if (is("SetDepthStencilMode")) {
        desc.depthStencilMode = static_cast<nvn::TextureDepthStencilMode>(word(1));
    } else if (is("SetStride")) {
        desc.stride = static_cast<int64_t>(x[1]);
    } else if (is("SetStorage")) {
        builder.pPool = reinterpret_cast<const vk::MemoryPool*>(x[1]), builder.offset = static_cast<int64_t>(x[2]);
    } else if (is("SetPackagedTextureLayout")) {
        const auto* pLayout = reinterpret_cast<const uint8_t*>(x[1]);
        desc.packagedLayout = {pLayout != nullptr, pLayout != nullptr ? pLayout[0] : uint8_t{0}};
    } else if (is("GetFlags")) {
        x[0] = static_cast<uint32_t>(desc.flags);
    } else if (is("GetStorageClass")) {
        x[0] = static_cast<uint32_t>(vk::GetStorageClass(desc.target));
    } else if (is("GetStorageSize")) {
        x[0] = vk::MeasureTexture(desc).size;
    } else if (is("GetStorageAlignment")) {
        x[0] = vk::MeasureTexture(desc).alignment;
    } else if (is("GetZCullStorageSize")) {
        x[0] = 0;
    } else {
        return false;
    }
    return true;
}

/// The same for a texture's questions. Its making and its end are the renderer's too: refused, as the port's are
/// (vk::g_pBeforeTextureWork)
bool AnswerForTexture(const char* pName, GuestContext* pContext) {
    constexpr const char kPrefix[] = "nvnTextureGet";
    if (std::strncmp(pName, kPrefix, sizeof kPrefix - 1) != 0) return false;
    pName += sizeof kPrefix - 1;
    uint64_t* x = reinterpret_cast<uint64_t*>(pContext);   // (HOS_CTX_X 0)
    uint64_t& x0 = x[0];
    const auto is = [&](const char* pWhat) { return std::strcmp(pName, pWhat) == 0; };
    const auto& texture = *reinterpret_cast<const vk::Texture*>(x0);
    if (is("Target")) {
        x0 = static_cast<uint32_t>(texture.GetTarget());
    } else if (is("Format")) {
        x0 = static_cast<uint32_t>(texture.GetFormat());
    } else if (is("Flags")) {
        x0 = static_cast<uint32_t>(texture.GetFlags());
    } else if (is("Width")) {
        x0 = static_cast<uint32_t>(texture.GetWidth());
    } else if (is("Height")) {
        x0 = static_cast<uint32_t>(texture.GetHeight());
    } else if (is("Depth")) {
        x0 = static_cast<uint32_t>(texture.GetDepth());
    } else if (is("Levels")) {
        x0 = static_cast<uint32_t>(texture.GetLevels());
    } else if (is("Samples")) {
        x0 = static_cast<uint32_t>(texture.GetSamples());
    } else if (is("Stride")) {
        x0 = texture.GetStride();
    } else if (is("TextureAddress")) {
        x0 = texture.GetGpuAddress();
    } else if (is("Swizzle")) {   // (a place for each channel's)
        for (int i = 0; i < 4; i++) *reinterpret_cast<int32_t*>(x[i + 1]) = static_cast<int32_t>(texture.GetSwizzle(i));
    } else if (is("StorageClass")) {
        x0 = static_cast<uint32_t>(vk::GetStorageClass(texture.GetTarget()));
    } else if (is("StorageSize")) {
        x0 = texture.GetStorageSize();
    } else if (is("MemoryOffset")) {
        x0 = static_cast<uint64_t>(texture.GetOffset());
    } else {
        return false;
    }
    return true;
}

bool RefuseProc(const char* pName, GuestContext* pContext) {
    if (!twin::InChild()) return false;
    if (AnswerForPool(pName, pContext) || AnswerForBuffer(pName, pContext) || AnswerForView(pName, pContext) ||
        AnswerForTextureBuilder(pName, pContext) || AnswerForTexture(pName, pContext)) {
        return true;
    }
    if (RunsAsItIs(pName)) return false;
    if (LeavesNothing(pName)) return true;
    twin::RefuseGpu(pName);
    return false;
}

void ChildStart() {
    SetNvnProcHook(RefuseProc);
    nn::gfx::g_pBeforeCommand = [] { twin::RefuseGpu("it records a command"); };
    vk::g_pBeforePoolWork = [] {
        twin::RefuseGpu("it makes or ends a memory pool");
        return false;
    };
    vk::g_pBeforeTextureWork = [] {
        twin::RefuseGpu("it makes, moves or ends a texture");
        return false;
    };
    nn::gfx::g_pBeforeSubmission = [] { twin::RefuseGpu("it submits, waits, signals or presents"); };
}

/// debug.twin: the labels (a trailing * a prefix) and the samples per function
struct Choice {
    char text[2048];
    const char* pPatterns[kPatterns];
    int count;
    uint32_t samples;
};

/// a setting's labels: separated by commas (those outside a name's parameters), a trailing * a prefix; @<n> after them the samples
Choice Parse(const char* pText) {
    Choice c = {};
    c.samples = 6;
    if (std::strlen(pText) >= sizeof c.text) host::Fatal("twin: more than %zu characters of names: %s", sizeof c.text - 1, pText);
    std::strcpy(c.text, pText);
    if (char* pAt = std::strchr(c.text, '@')) {
        *pAt = 0;
        c.samples = uint32_t(std::strtoul(pAt + 1, nullptr, 10));
    }
    int depth = 0;
    bool start = true;
    for (char* p = c.text; *p; p++) {
        if (start) {
            if (c.count == kPatterns) host::Fatal("twin: more than %d names: %s", kPatterns, pText);
            c.pPatterns[c.count++] = p;
        }
        depth += (*p == '(') - (*p == ')');
        start = *p == ',' && depth == 0;
        if (start) *p = 0;
    }
    return c;
}

const Choice& Chosen() {
    static const Choice s_Choice = [] {
        const Choice c = Parse(setting_str(SET_DBG_TWIN));
        if (c.count) hos_log("twin: sampling %d pattern(s), %u samples a function (docs/twin.md)", c.count, c.samples);
        return c;
    }();
    return s_Choice;
}

/// debug.orig: the functions whose game body runs in the frames of game code
const Choice& OrigChosen() {
    static const Choice s_Choice = [] {
        const Choice c = Parse(setting_str(SET_DBG_ORIG));
        if (c.count) hos_log("orig: %d pattern(s) run the game's body in the frames of game code (docs/dlist.md)", c.count);
        return c;
    }();
    return s_Choice;
}

/// a label one of the patterns names and none of those with a leading - (an exception: *,-nn::vfx::* every one but the effects')
bool MatchesIn(const Choice& c, const char* pLabel) {
    bool in = false;
    for (int i = 0; i < c.count; i++) {
        const char* p = c.pPatterns[i];
        const bool out = *p == '-';
        p += out;
        const size_t n = std::strlen(p);
        if (n && p[n - 1] == '*' ? std::strncmp(pLabel, p, n - 1) == 0 : std::strcmp(pLabel, p) == 0) {
            if (out) return false;
            in = true;
        }
    }
    return in;
}

bool Matches(const char* pLabel) { return MatchesIn(Chosen(), pLabel); }

/// The game's body in place of the port, on a stack of its own: the call's context may hold the caller's entry SP, not
/// its SP now (docs/twin.md, "One sample"), and the body's frames there would overwrite the caller's. The call's x0-x8,
/// v0-v7 and its stack arguments go in; x0, x1 and v0-v3 come back, as a port's entry leaves them
void RunGameBody(const TwinSite& site, GuestContext* pContext, void (*pGame)(GuestContext*)) {
    auto* pBytes = reinterpret_cast<unsigned char*>(pContext);
    HosGuestArgs args = {};
    std::memcpy(args.x, pBytes + HOS_CTX_X, sizeof args.x);
    std::memcpy(args.v, pBytes + HOS_CTX_V, sizeof args.v);
    args.xs = 0x1ff, args.vs = 0xff;
    uint64_t sp;
    std::memcpy(&sp, pBytes + HOS_CTX_X + 31 * 8, sizeof sp);
    const uint32_t stackSize = (site.stackSize + 15) & ~15u;
    HosGuestRet ret;
    hos_guest_call(site.pLabel, reinterpret_cast<uint64_t>(pGame), &args,
                   stackSize ? reinterpret_cast<const void*>(sp) : nullptr, stackSize, &ret);
    std::memcpy(pBytes + HOS_CTX_X, &ret.x0, 8);
    std::memcpy(pBytes + HOS_CTX_X + 8, &ret.x1, 8);
    std::memcpy(pBytes + HOS_CTX_V, ret.v, sizeof ret.v);
}

/// the calls sampled: 1, 2, 5, 10, 20, 50, ...
bool SampledNumber(uint32_t n) {
    while (n >= 10 && n % 10 == 0) n /= 10;
    return n == 1 || n == 2 || n == 5;
}

/// debug.twin_cases: the cases of this call of which there are too few samples
uint32_t ListWantedCases(const TwinSite& site, const TwinCases& cases, const GuestContext* pContext) {
    static const auto s_Samples = static_cast<uint32_t>(setting_int(SET_DBG_TWIN_CASES));
    const uint32_t bits = cases.pGet(reinterpret_cast<const uint64_t*>(reinterpret_cast<const unsigned char*>(pContext) + HOS_CTX_X));
    uint32_t wanted = 0;
    for (int i = 0; i < 32; i++) {
        if ((bits >> i & 1) != 0 && site.caseSamples[i].load(std::memory_order_relaxed) < s_Samples) wanted |= 1u << i;
    }
    return wanted;
}

/// Counts the sample for its cases, and logs them
void CountCases(TwinSite& site, const TwinCases& cases, uint32_t wanted) {
    for (int i = 0; i < 32; i++) {
        if ((wanted >> i & 1) == 0) continue;
        site.caseSamples[i].fetch_add(1, std::memory_order_relaxed);
        hos_log("twin-case: %s: %s", site.pLabel, cases.pNames[i]);
    }
}

std::atomic_flag s_Busy = ATOMIC_FLAG_INIT;

void Sample(TwinSite& site, uint32_t number, GuestContext* pContext, void (*pGame)(GuestContext*), void (*pPort)(GuestContext*)) {
    static uint64_t s_Raw[kRanges][3];
    static twin::Range s_Ranges[kRanges];
    static char s_Out[64 << 10];
    const int n = hos_mem_ranges(s_Raw, kRanges);
    int count = 0;
    twin::Call call = {};
    for (int i = 0; i < n && i < kRanges; i++) {
        // (whole pages: the image's last page is shared with the executable's own data, which is not the guest's)
        const uint64_t lo = AlignUp(s_Raw[i][0], kPage), hi = AlignDown(s_Raw[i][0] + s_Raw[i][1], kPage);
        if (hi > lo) s_Ranges[count++] = {lo, hi - lo};
        if (s_Raw[i][2] == 0) call.imageHost = s_Raw[i][0], call.imageSize = s_Raw[i][1];
    }
    uint64_t sp;
    std::memcpy(&sp, reinterpret_cast<const unsigned char*>(pContext) + HOS_CTX_X + 31 * 8, sizeof sp);
    call.pLabel = site.pLabel;
    call.number = number;
    call.pContext = pContext;
    call.contextSize = HOS_CTX_SIZE;
    call.pGame = pGame;
    call.pPort = pPort;
    call.result = site.result;
    call.stackSize = site.stackSize;
    call.pRanges = s_Ranges;
    call.rangeCount = count;
    // (the pools whose memory is a Vulkan mapping, which a fork shares: whole pages, in order, those that touch joined)
    constexpr int kPools = 8192;
    static vk::AddressRange s_RawShared[kPools];
    static twin::Range s_Shared[kPools];
    const int mapped = static_cast<int>(vk::ListMappedRanges(s_RawShared));
    if (mapped > kPools) hos_log("twin: %d pools mapped from Vulkan, the first %d kept apart (docs/twin.md)", mapped, kPools);
    int shared = 0;
    for (int i = 0; i < mapped && i < kPools; i++) {
        const uint64_t lo = AlignDown(s_RawShared[i].cpu, kPage), hi = AlignUp(s_RawShared[i].cpu + s_RawShared[i].size, kPage);
        if (shared && lo <= s_Shared[shared - 1].base + s_Shared[shared - 1].size) {
            const uint64_t end = s_Shared[shared - 1].base + s_Shared[shared - 1].size;
            if (hi > end) s_Shared[shared - 1].size = hi - s_Shared[shared - 1].base;
        } else {
            s_Shared[shared++] = {lo, hi - lo};
        }
    }
    call.pShared = s_Shared;
    call.sharedCount = shared;
    // (the stack below SP: the body's own frames; the thread's free call stacks: a guest call's, which the port makes)
    static twin::Range s_Skips[1 + 64];
    s_Skips[0] = {sp - (1u << 20), 1u << 20};
    uint64_t stacks[64][2];
    const int stackCount = hos_call_stacks(stacks, 64);
    for (int i = 0; i < stackCount; i++) s_Skips[1 + i] = {stacks[i][0], stacks[i][1]};
    call.pSkips = s_Skips;
    call.skipCount = 1 + stackCount;
    static twin::HostField s_Hosts[8];
    int hosts = 0;
    for (const HostFieldOf& h : kHostFields) {
        if (hosts == 8 || std::strcmp(h.pLabel, site.pLabel) != 0) continue;
        uint64_t base;
        std::memcpy(&base, reinterpret_cast<const unsigned char*>(pContext) + HOS_CTX_X + h.reg * 8, sizeof base);
        s_Hosts[hosts++] = {base + h.offset, h.size, h.pWhat};
    }
    call.pHosts = s_Hosts;
    call.hostCount = hosts;
    call.pChildStart = ChildStart;
    call.imageGuest = hos_image_base;
    twin::Run(call, s_Out, sizeof s_Out);
    for (char* p = s_Out; *p;) {
        char* pEnd = std::strchr(p, '\n');
        if (pEnd) *pEnd = 0;
        hos_log("twin: %s", p);
        if (!pEnd) break;
        p = pEnd + 1;
    }
}

}  // namespace

void Twin(TwinSite& site, GuestContext* pContext, void (*pGame)(GuestContext*), void (*pPort)(GuestContext*)) {
    if (hos_code_game) {
        int8_t orig = site.orig.load(std::memory_order_relaxed);
        if (orig < 0) {
            orig = MatchesIn(OrigChosen(), site.pLabel) ? 1 : 0;
            site.orig.store(orig, std::memory_order_relaxed);
        }
        if (orig) {
            RunGameBody(site, pContext, pGame);
            return;
        }
    }
    int8_t chosen = site.chosen.load(std::memory_order_relaxed);
    if (chosen < 0) {
        chosen = Matches(site.pLabel) ? 1 : 0;
        site.chosen.store(chosen, std::memory_order_relaxed);
    }
    if (chosen && !twin::InChild()) {
        const uint32_t number = site.calls.fetch_add(1, std::memory_order_relaxed) + 1;
        static const bool s_HasCases = setting_int(SET_DBG_TWIN_CASES) > 0;
        if (const TwinCases* pCases = s_HasCases ? FindTwinCases(site.pLabel) : nullptr) {
            if (const uint32_t wanted = ListWantedCases(site, *pCases, pContext); wanted != 0 && !s_Busy.test_and_set()) {
                CountCases(site, *pCases, wanted);
                Sample(site, number, pContext, pGame, pPort);
                s_Busy.clear();
            }
            pPort(pContext);
            return;
        }
        // (one twin at a time: a sampled call while another thread's runs is put off to the function's next call)
        const bool due = SampledNumber(number) || site.pending.load(std::memory_order_relaxed);
        if (due && site.samples.load(std::memory_order_relaxed) < Chosen().samples) {
            if (!s_Busy.test_and_set()) {
                site.pending.store(false, std::memory_order_relaxed);
                site.samples.fetch_add(1, std::memory_order_relaxed);
                Sample(site, number, pContext, pGame, pPort);
                s_Busy.clear();
            } else {
                site.pending.store(true, std::memory_order_relaxed);
            }
        }
    }
    pPort(pContext);
}

}  // namespace ounce
