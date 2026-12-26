#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "vk/vk_MemoryPool.h"

// The compute version of the anti-aliasing (SMAA): edges, blend weights, blending

namespace agl {
struct Viewport;
struct TextureSamplerData;
class RenderBuffer;
}  // namespace agl
namespace engine::res {
struct PackResource;
}  // namespace engine::res
namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

struct RmViewRecord;
struct UpscaleArguments;

/// Where a network's lookup texture lies, as its pack describes it
struct SmaaTextureDesc {
    vk::MemoryPool* pPool = nullptr;   // +0x00
    u64 offset = 0;          // +0x08: in the pool
    u64 size = 0;            // +0x10
    u32 width = 0;           // +0x18
    u32 height = 0;          // +0x1c
    nn::gfx::NvnFormat format = nn::gfx::NvnFormat::None;   // +0x20
    nn::gfx::NvnTextureSwizzle swizzle[4] = {};   // +0x24
    u32 reserved34 = 0;
};
static_assert(sizeof(SmaaTextureDesc) == 0x38);

/// What a network's texture is made of (gsys::SmaaTextureSet::Initialize's)
struct SmaaTextureSource {
    const SmaaTextureDesc* pDesc = nullptr;
    s32 samplerId = 0;            // +0x08: the handle's sampler
    nn::gfx::NvnTextureFlags flags = nn::gfx::NvnTextureFlags::None; // +0x0c
    const NvnDeviceObject* pDevice = nullptr;   // +0x10
};

/// The game's two functions that give a texture an id and take it back, and what they are given: code pointers
/// (ndsr_texture_register_cb: the user's +0x10; ndsr_texture_release_cb: its +0x18)
struct SmaaTextureCallbacks {
    u64 registerTexture = 0;
    u64 releaseTexture = 0;
    void* pUser = nullptr;   // the network table's ids (SmaaDescriptors)
};

/// A network's textures: an NVN texture, its id and its handle each
struct SmaaTextureSet {
    struct Texture {
        vk::Texture object = {};
        s32 id = 0;             // +0x80
        u32 reserved84 = 0;
        nn::gfx::DescriptorHandle handle{};   // +0x88
    };
    static_assert(sizeof(Texture) == 0x90);
    static constexpr s32 TextureCount = 2;

    Texture textures[TextureCount];   // +0x000
    u32 count = 0;                    // +0x120
    u32 reserved124 = 0;
    SmaaTextureCallbacks callbacks;   // +0x128

    /// The texture of the pack's storage, its id from the callbacks' register function and its handle
    GUEST_REPLACE() void Initialize(s32 index, const SmaaTextureSource& source);
};
static_assert(NN_OFFSETOF(SmaaTextureSet, callbacks) == 0x128);
static_assert(sizeof(SmaaTextureSet) == 0x140);

/// The network table's ids of textures and samplers, which the networks' set-up registers through (the table's +0xd8)
struct GUEST_CLASS(vt_smaa_descriptors) SmaaDescriptors {
    GUEST_VIRTUAL(0x10) s32 RegisterTexture(const vk::Texture* pTexture, const vk::TextureView* pView);
    /// (the game registers a sampler of its own settings, not this one)
    GUEST_VIRTUAL(0x20) s32 RegisterSampler(const nn::gfx::SamplerState* pSampler);

    const void* pVtable;
};

/// The programs of the compute passes and the memory they share
struct SmaaPrograms {
    struct GroupSize {
        u16 x = 1;
        u16 y = 1;
    };

    nn::gfx::Program edge;   // +0x000
    nn::gfx::Program weights;   // +0x0a0
    nn::gfx::Program blend;   // +0x140
    nn::gfx::Program blendFlagged;   // +0x1e0
    nn::gfx::Program blendFlaggedRgb9e5f;   // +0x280: for RGB9E5F
    GroupSize edgeGroup;                     // +0x320
    GroupSize blendGroup;                    // +0x324
    GroupSize blendFlaggedGroup;             // +0x328
    GroupSize blendFlaggedRgb9e5fGroup;        // +0x32c
    SmaaTextureSet textures;                 // +0x330: the first the lookup texture
    u64 argumentAddress = 0;                 // +0x470: the edge count: a block and a dispatch's arguments
    u64 argumentSize = 0;                    // +0x478

    /// Where each of them is in the network's pack
    struct Source {
        struct Shader {
            const void* pControl = nullptr;
            u64 code = 0;   // the GPU address
        };
        Shader shaders[5];               // +0x00: edge, weights, blend, blendFlagged, blendFlaggedRgb9e5f
        GroupSize groups[4];             // +0x50: edge, blend, blendFlagged, blendFlaggedRgb9e5f
        SmaaTextureDesc lookupTexture;   // +0x60
        u64 argumentAddress = 0;         // +0x98
        u64 argumentSize = 0;            // +0xa0
        s32 samplerId = 0;               // +0xa8: the lookup texture's
    };
    static_assert(NN_OFFSETOF(Source, lookupTexture) == 0x60);
    static_assert(NN_OFFSETOF(Source, samplerId) == 0xa8);

    /// The five programs, the group sizes, the lookup texture and the argument buffer (ndsr_compute_programs_init)
    void Initialize(NvnDeviceObject* pNvnDevice, const SmaaTextureCallbacks& callbacks, const Source& source);
    nn::gfx::DescriptorHandle GetLookupTexture() const { return textures.textures[0].handle; }
};
static_assert(NN_OFFSETOF(SmaaPrograms, blendFlaggedRgb9e5f) == 0x280);
static_assert(NN_OFFSETOF(SmaaPrograms, edgeGroup) == 0x320);
static_assert(NN_OFFSETOF(SmaaPrograms, textures) == 0x330);
static_assert(NN_OFFSETOF(SmaaPrograms, argumentAddress) == 0x470);

/// One layer configuration of a network: three programs, each with its weights
struct SmaaNetworkLayer {
    struct Part {
        nn::gfx::Program program;
        u64 weights = 0;          // +0xa0: their GPU address
        u32 weightSize = 0;       // +0xa8
        /// The pack's first word of the part. The first part's says how the layer enlarges: in blocks of
        /// the picture of that size
        struct Parameter {
            u8 blockWidth = 0;
            u8 blockHeight = 0;
            u8 terms = 0;      // the ratio: the output's term above the picture's, each less 1
            u8 kindBits = 0;   // UpscaleNetwork::kindBits

            u32 GetInputTerm() const { return (terms & 0xfu) + 1; }
            u32 GetOutputTerm() const { return (terms >> 4) + 1u; }
        };
        Parameter parameter;      // +0xac
    };
    static_assert(sizeof(Part) == 0xb0);
    /// Where a part is in the pack
    struct PartSource {
        const Part::Parameter* pParameter = nullptr;
        u64 weights = 0;
        u64 weightSize = 0;
        const void* pControl = nullptr;
        u64 code = 0;
    };
    static constexpr u32 PartCount = 3;

    Part parts[PartCount];
};
static_assert(sizeof(SmaaNetworkLayer) == 0x210);

struct SmaaSize {
    s32 width;
    s32 height;
};

/// What a network is made of (ndsr_network_build's)
struct SmaaNetworkSource {
    NvnDeviceObject* pNvnDevice = nullptr;
    SmaaDescriptors* pDescriptors = nullptr;
    void* pMemory = nullptr;   // the pack, the pool's storage
    u64 size = 0;
};

/// A network and its programs
struct SmaaNetwork {
    static constexpr u32 Kind_FirstCompute = 5;   // kinds 5 and 6 run the compute passes
    static constexpr u32 ComputeKinds = 2;
    static constexpr u32 LayerCount = 16;
    static constexpr u32 SamplerCount = 4;
    static constexpr u32 Sampler_Linear = 0;           // the colour's
    static constexpr u32 Sampler_NearestBorder = 3;    // the edges' and the weights'

    struct Sampler {
        nn::gfx::SamplerStorage storage;
        s32 id = -1;            // +0x40
        u32 reserved44 = 0;
    };
    static_assert(sizeof(Sampler) == 0x48);

    u32 kind = 0;                    // +0x0000
    u8 reserved0004[4] = {};
    u8 graphicsPrograms[0x460] = {}; // +0x0008: (the other kinds': none, no-smaa-graphics)
    SmaaPrograms programs;           // +0x0468
    SmaaNetworkLayer layers[LayerCount];   // +0x08e8
    u64 layerCount = 0;              // +0x29e8
    Sampler samplers[SamplerCount];  // +0x29f0
    vk::MemoryPool pool = {};   // +0x2b10: the pool of the pack
    SmaaDescriptors* pDescriptors = nullptr;   // +0x2c10
    const NvnDeviceObject* pDevice = nullptr;   // +0x2c18
    u64 reserved2c20 = 0;

    /// The network of the pack: its pool, samplers, programs, lookup texture and layers. unused:
    /// what the game passes in x1, not read
    GUEST_REPLACE() static SmaaNetwork* Setup(void* pMemory, u64 unused, const SmaaNetworkSource& source);
    /// Of the light kind: the picture's size for the output's, smaller by the ratio as nearly as its blocks allow (ndsr_network_out_size)
    SmaaSize GetPictureSize(SmaaSize output, f32 ratio) const;
};
static_assert(NN_OFFSETOF(SmaaNetwork, programs) == 0x468);
static_assert(NN_OFFSETOF(SmaaNetwork, layers) == 0x8e8);
static_assert(NN_OFFSETOF(SmaaNetwork, layerCount) == 0x29e8);
static_assert(NN_OFFSETOF(SmaaNetwork, samplers) == 0x29f0);
static_assert(NN_OFFSETOF(SmaaNetwork, pool) == 0x2b10);
static_assert(NN_OFFSETOF(SmaaNetwork, pDescriptors) == 0x2c10);
static_assert(NN_OFFSETOF(SmaaNetwork, pDevice) == 0x2c18);
static_assert(sizeof(SmaaNetwork) == 0x2c28);

/// One of the networks that upscale, seen as what chooses its call (the other views of the same object: SmaaNetwork)
struct UpscaleNetwork {
    enum Kind : u32 { Kind_Fixed = 1, Kind_Variable = 2, Kind_VariableLight = 3 };
    static constexpr u32 KindCount = 3;

    Kind GetKind() const;
    GUEST_CALL() void RunFixed(NvnCommandBufferObject* pCommands, const UpscaleArguments& arguments);
    GUEST_CALL() void RunVariable(NvnCommandBufferObject* pCommands, const UpscaleArguments& arguments);
    GUEST_CALL() void RunLight(NvnCommandBufferObject* pCommands, const UpscaleArguments& arguments);
    /// The upscaler that the player chose, or RunLight, the game's
    void RunVariableLight(NvnCommandBufferObject* pCommands, const UpscaleArguments& arguments);

    u8 reserved000[0x997] = {};
    u8 kindBits = 0;   // +0x997: the kind's number, from bit 4 on
};
static_assert(NN_OFFSETOF(UpscaleNetwork, kindBits) == 0x997);

static constexpr u32 UpscaleNetworkCount = 3;

/// The ratios of the output to the picture that a network can enlarge by, from the smallest
struct UpscaleRatios {
    static constexpr u32 MaxCount = 16;

    f32 ratios[MaxCount] = {};
    u32 count = 0;   // +0x40

    /// The largest ratio of them that is at most the wanted one; the smallest when none is (ndsr_ratio_index, ndsr_ratio_get)
    f32 GetNearest(f32 wanted) const;
};
static_assert(sizeof(UpscaleRatios) == 0x44);

/// What the networks share: their ratios, and texture ids for the passes' own views, given out in turn
struct SmaaShared {
    static constexpr s32 Count = 12;

    UpscaleRatios ratios[UpscaleNetworkCount];   // +0x00
    u32 reservedcc = 0;
    sead::Heap* pHeap = nullptr;   // +0xd0
    SmaaDescriptors descriptors;   // +0xd8
    s32 ids[Count] = {};   // +0xe0
    u32 next = 0;          // +0x110

    s32 Take();
};
static_assert(NN_OFFSETOF(SmaaShared, descriptors) == 0xd8);
static_assert(NN_OFFSETOF(SmaaShared, ids) == 0xe0);
static_assert(NN_OFFSETOF(SmaaShared, next) == 0x110);

/// Which network the scene asks for
enum class UpscaleRequest : u32 {
    Fixed = 0,           // (and every other value)
    Variable = 1,
    VariableLight = 2,   // the game's own
};

struct SmaaRenderer {
    static constexpr u32 NetworkCount = UpscaleNetworkCount;
    static constexpr u32 NoNetwork = ~0u;

    struct Table {
        SmaaNetwork* pNetworks[NetworkCount] = {};
        SmaaShared* pShared = nullptr;   // +0x18

        struct Source {
            sead::Heap* pHeap;
            engine::res::PackResource* pArchive;   // agl's resources
        };
        /// The network that the game asks for, agl_ndsr_vr_light.pck's (a scene's request is always UpscaleRequest::VariableLight). The archive
        /// has two more, of fixed ratios and of the full variable kind, which are left out here with their programs (game.toml's
        /// shaders_left_out)
        GUEST_REPLACE() void Load(const Source& source);
    };

    u8 isEnabled = 0;
    u8 reserved01[3] = {};
    u32 viewMask = 0;                // +0x04: the views it is for, a bit a slot
    /// What is set for a network
    struct Entry {
        f32 ratio = 0.0f;        // +0x00: the output's size to the picture's, one the network has
        f32 wantedRatio = 0.0f;  // +0x04
        u8 isDithered = 0;       // +0x08: of the variable kind (the name is a guess)
        f32 sharpening = 0.0f;   // +0x0c: (the name is a guess)
        s32 config = 0;          // +0x10: the network's configuration
        f32 scale = 1.0f;        // +0x14
        u8 isUpscaled = 0;       // +0x18: the network runs
    };
    static_assert(sizeof(Entry) == 0x1c);

    Table* pTable = nullptr;         // +0x08
    u32 networkIndex = 0;            // +0x10: the network that runs (NoNetwork, as anything past the last: the first)
    Entry entries[NetworkCount] = {};   // +0x14

    using Size = SmaaSize;
    /// The first network of the requested kind runs, or none (ndsr_stage_pick_network)
    void PickNetwork(UpscaleRequest request);
    /// The ratio wanted of the network that runs, and the nearest it has (ndsr_stage_ratio_refresh, ndsr_stage_ratio_set)
    void SetRatio(f32 ratio);
    /// The size of a view's 3D for the output's at the scale (the smaller one), and what the network does with it. Above 1 the 3D is larger
    /// than the output, and the host's upscaler takes it down (ounce_Upscale.h). leastSize: of the kinds that are left out
    GUEST_REPLACE() Size UpdateScale(Size output, u32 leastSize, f32 scaleX, f32 scaleY);
    Entry& GetEntry() { return entries[networkIndex < NetworkCount ? networkIndex : 0u]; }

    /// The anti-aliased picture of the colour texture (pass_smaa_edge).
    void Draw(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
              u32 drawFlags);

    /// The same into a texture in between, then by the network into the output (pass_smaa_output). viewSize: may be 0
    void DrawUpscaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                      Size viewSize);

    /// At the entry's scale: by the upscaler when the sizes differ (ndsr_stage_pass)
    void DrawScaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                    Size offset);

    static constexpr u32 DrawFlag_Flagged = 1u << 0;   // the blending takes its flagged program ...
    static constexpr u32 DrawFlag_Barrier = 1u << 0;   // ... and a barrier follows

private:
    void DrawTo(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                Size offset);
    const Entry& GetEntry() const { return entries[networkIndex < NetworkCount ? networkIndex : 0u]; }
    SmaaNetwork& GetNetwork() const { return *pTable->pNetworks[networkIndex < NetworkCount ? networkIndex : 0u]; }
};
static_assert(NN_OFFSETOF(SmaaRenderer, viewMask) == 0x4);
static_assert(NN_OFFSETOF(SmaaRenderer, pTable) == 0x8);
static_assert(NN_OFFSETOF(SmaaRenderer, networkIndex) == 0x10);
static_assert(NN_OFFSETOF(SmaaRenderer, entries) == 0x14);

/// The layer's anti-aliasing: the colour texture into the buffer's, over the viewport (gsys::SmaaLayer::Draw)
struct SmaaLayer {
    struct Target {
        agl::DynamicTexture* pColor = nullptr;
        agl::RenderBuffer* pBuffer = nullptr;
        const agl::Viewport* pViewport = nullptr;
    };

    u8 reserved000[0x2f8] = {};
    SmaaRenderer* pRenderer = nullptr;   // +0x2f8

    GUEST_REPLACE() void Draw(agl::DrawHolder& holder, const Target& target);
};
static_assert(NN_OFFSETOF(SmaaLayer, pRenderer) == 0x2f8);

/// SmaaSettings::flags
enum class SmaaSettingsFlag : u32 {
    None = 0,
    History = 1u << 0,
    SecondHistory = 1u << 1,
    Unk2 = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(SmaaSettingsFlag)

/// The anti-aliasing's settings and its textures, by view
struct SmaaSettings {
    struct View {
        u8 reserved000[0x100] = {};
        void* pSecondHistory = nullptr;   // +0x100
        void* pHistory = nullptr;         // +0x108
        u8 reserved110[0x10] = {};
        void* pUnk120 = nullptr;          // +0x120
        u8 reserved128[0x18] = {};
    };
    static_assert(sizeof(View) == 0x140);

    u8 reserved000[0x1c0] = {};
    u32 viewCount = 0;      // +0x1c0
    u8 reserved1c4[4] = {};
    View* pViews = nullptr; // +0x1c8
    u8 reserved1d0[0x278 - 0x1d0] = {};
    SmaaSettingsFlag flags = SmaaSettingsFlag::None;  // +0x278

    /// The anti-aliased colour into the buffer
    GUEST_CALL() void Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
              agl::TextureSamplerData& color);
    View& GetView(u32 slot) const { return pViews[slot < viewCount ? slot : 0u]; }
};
static_assert(NN_OFFSETOF(SmaaSettings, pViews) == 0x1c8);
static_assert(NN_OFFSETOF(SmaaSettings, flags) == 0x278);

/// What the game's anti-aliasing object is given
struct SmaaInput {
    const RmViewRecord* pView = nullptr;
    void* pColor = nullptr;
    void* pLinearDepth = nullptr;
    void* pReducedDepth = nullptr;
    void* pTextureB = nullptr;
    void* pBuffer = nullptr;
    const agl::Viewport* pViewport = nullptr;
    void* pHistory = nullptr;
    void* pSecondHistory = nullptr;
    void* pUnk120 = nullptr;
    u8 isUnk2 = 0;
};

/// The game's own anti-aliasing with a history (a sead delegate: its object's method draws it)
struct GUEST_CLASS(vt_smaa_output_delegate) SmaaOutput {
    GUEST_VIRTUAL(0x0) void Draw(agl::DrawHolder& holder, SmaaInput& input);

    const void* pVirtuals = nullptr;
};

}  // namespace gsys
