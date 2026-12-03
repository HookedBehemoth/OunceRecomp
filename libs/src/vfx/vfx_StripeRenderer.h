#pragma once

// The three renderers of stripes, as the engine makes them (their names are not in the game's file).
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {

/// A point of a StripeA: where the emitter was
struct StripePoint {
    nn::util::Float3 position;
    f32 width = 0.0f;
    u8 reserved10[0x60 - 0x10] = {};
    f32 sortKey = 0.0f;   // the largest is drawn first
};
static_assert(sizeof(StripePoint) == 0x64);
static_assert(NN_OFFSETOF(StripePoint, sortKey) == 0x60);

enum class StripeConnection : s32 {
    None = 0,
    Ring = 1,      // the last point with the first
    Emitter = 2,   // the emitter with the first point
};

/// One stripe for the emitter
struct StripeARenderer {
    u8 reserved000[0x1a0] = {};
    TemporaryBuffer vertices{};
    TemporaryBuffer drawBlocks{};
    RendererResource* pResource = nullptr;
    StripePoint* pPoints = nullptr;
    s32 usedPointCount = 0;
    u8 reserved2d4[0x2e0 - 0x2d4] = {};
    const StripePoint* pSourcePoints = nullptr;
    u32 sourcePointCount = 0;
    u8 reserved2ec[0x2f8 - 0x2ec] = {};
    s32 pointCount = 0;
    s32 vertexCount = 0;
    u32 maxVertexCount = 0;
    u8 reserved304[0x390 - 0x304] = {};
    nn::util::Float3 emitterPosition;
    u8 reserved39c[4] = {};
    nn::util::Float3 normal;
    u8 reserved3ac[0x3b8 - 0x3ac] = {};
    const s32* pIsCrossed = nullptr;   // 1: a second stripe across the first
    u8 reserved3c0[8] = {};
    const s32* pDivisionCount = nullptr;
    const StripeConnection* pConnection = nullptr;

    /// f_81299720: the frame's vertices
    void Write(s32 copy);
    /// f_8129a130. The command buffer's set-up is done
    void Draw(void* pNvnCommands, const RenderInfo& info) const;

private:
    struct Vertex;
    void AddVertex(Vertex* pVertices, const nn::util::Float3& position, f32 width, const nn::util::Float3& tangent);
    void AddCurve(Vertex* pVertices, const nn::util::Float3& begin, const nn::util::Float3& end, f32 width,
                  const nn::util::Float3& beginTangent, const nn::util::Float3& endTangent, s32 divisionCount);
    void AddConnection(Vertex* pVertices, s32 last, s32 divisionCount);
    void AddSegments(Vertex* pVertices, s32 last, s32 divisionCount);
    bool IsConnected() const;
};
static_assert(NN_OFFSETOF(StripeARenderer, pResource) == 0x2c0);
static_assert(NN_OFFSETOF(StripeARenderer, pSourcePoints) == 0x2e0);
static_assert(NN_OFFSETOF(StripeARenderer, emitterPosition) == 0x390);
static_assert(NN_OFFSETOF(StripeARenderer, maxVertexCount) == 0x300);
static_assert(NN_OFFSETOF(StripeARenderer, pIsCrossed) == 0x3b8);
static_assert(NN_OFFSETOF(StripeARenderer, pDivisionCount) == 0x3c8);

/// A StripeB's or StripeC's points: a ring of the particle's last places
struct StripeBPoint {
    nn::util::Float3 position;
    f32 unk0c = 0.0f;
    u8 reserved10[0x1c - 0x10] = {};
    nn::util::Float3 direction;
    nn::util::Float3 secondDirection;
    f32 unk34 = 0.0f;
    f32 unk38 = 0.0f;
};
static_assert(sizeof(StripeBPoint) == 0x3c);

struct StripeCPoint {
    nn::util::Float3 position;
    f32 unk0c = 0.0f;
    nn::util::Float3 direction;
    nn::util::Float3 secondDirection;
    f32 unk28 = 0.0f;
};
static_assert(sizeof(StripeCPoint) == 0x2c);

template <typename Point>
struct ParticleStripe {
    u8 reserved00[4] = {};
    u32 unk04 = 0;
    u32 unk08 = 0;
    nn::util::Float4 unk0c;
    nn::util::Float3 unk1c;
    s32 firstPoint = 0;
    u8 reserved2c[4] = {};
    s32 pointCount = 0;
    u8 isDrawn = 0;
    u8 unk35 = 0;
    u8 reserved36[2] = {};
    const Point* pPoints = nullptr;
    u8 reserved40[0x10] = {};
};
static_assert(sizeof(ParticleStripe<StripeBPoint>) == 0x50);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, unk1c) == 0x1c);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, pPoints) == 0x38);

/// A vertex of a StripeB or StripeC in the buffer
struct StripeVertex {
    nn::util::Float3 position;
    f32 unk0c;
    nn::util::Float3 direction;
    f32 unk1c;
    nn::util::Float3 secondDirection;
    f32 unk2c;
};
static_assert(sizeof(StripeVertex) == 0x30);

/// What comes before a stripe's vertices in the buffer
struct StripeHeader {
    nn::util::Float4 unk00;
    nn::util::Float3 unk10;
    s32 vertexCount;
    s32 maxVertexCount;
    u32 unk24;
    u32 unk28;
    u32 unk2c;
};
static_assert(sizeof(StripeHeader) == 0x30);

/// The particles' stripes: a ring
template <typename Point>
struct ParticleStripeList {
    const ParticleStripe<Point>* pStripes = nullptr;
    u32 stripeCount = 0;
    u32 firstStripe = 0;
    u32 endStripe = 0;
    s32 maxPointCount = 0;     // of a stripe
    s32 maxVertexCount = 0;
    s32 divisionCount = 0;

    u64 GetStripeSize() const { return sizeof(StripeHeader) + sizeof(StripeVertex) * static_cast<u64>(maxVertexCount); }
    s32 GetVertexCount(s32 pointCount) const { return pointCount + divisionCount * (pointCount - 1); }
    void Write(const TemporaryBuffer& vertices, s32 copy) const;
    /// A draw for each stripe. slot: of the vertices in the vertex shader; < 0: none
    void Draw(void* pNvnCommands, const TemporaryBuffer& vertices, s32 copy, s8 slot, bool isCrossed) const;

private:
    void WriteVertices(StripeVertex* pOut, const ParticleStripe<Point>& stripe) const;
};

/// A stripe for each particle
struct StripeBRenderer {
    u8 reserved000[0x1a0] = {};
    RendererResource* pResource = nullptr;
    TemporaryBuffer vertices{};
    const ParticleStripe<StripeBPoint>* pStripes = nullptr;
    u32 stripeCount = 0;
    u8 reserved244[0x260 - 0x244] = {};
    const s32* pIsCrossed = nullptr;
    const s32* pDivisionCount = nullptr;
    u8 reserved270[0x2b0 - 0x270] = {};
    s32 maxPointCount = 0;
    u8 reserved2b4[4] = {};
    s32 maxVertexCount = 0;
    u32 firstStripe = 0;
    u32 endStripe = 0;

    /// f_812a3dc0: the frame's vertices
    void Write(s32 copy) const;
    /// f_812a4420
    void Draw(void* pNvnCommands, const RenderInfo& info) const;

private:
    ParticleStripeList<StripeBPoint> GetList() const;
};
static_assert(NN_OFFSETOF(StripeBRenderer, pStripes) == 0x238);
static_assert(NN_OFFSETOF(StripeBRenderer, pIsCrossed) == 0x260);
static_assert(NN_OFFSETOF(StripeBRenderer, endStripe) == 0x2c0);

struct StripeCRenderer {
    u8 reserved000[0x1a0] = {};
    RendererResource* pResource = nullptr;
    TemporaryBuffer vertices{};
    const ParticleStripe<StripeCPoint>* pStripes = nullptr;
    u32 stripeCount = 0;
    u8 reserved244[0x260 - 0x244] = {};
    const s32* pIsCrossed = nullptr;
    const s32* pDivisionCount = nullptr;
    u8 reserved270[0x288 - 0x270] = {};
    s32 maxPointCount = 0;
    u8 reserved28c[4] = {};
    s32 maxVertexCount = 0;
    u32 firstStripe = 0;
    u32 endStripe = 0;

    /// f_812a87c0: the frame's vertices
    void Write(s32 copy) const;
    /// f_812a8dc0
    void Draw(void* pNvnCommands, const RenderInfo& info) const;

private:
    ParticleStripeList<StripeCPoint> GetList() const;
};
static_assert(NN_OFFSETOF(StripeCRenderer, pStripes) == 0x238);
static_assert(NN_OFFSETOF(StripeCRenderer, endStripe) == 0x298);

/// The frame's vertices of a renderer that has stripes
void WriteStripes(Renderer& renderer, s32 copy);
/// Binds what a stripe's draw needs but its vertices (f_81297ea0, f_812a0360, f_812a5f20)
void BindStripeResource(const RendererResource& resource, nn::gfx::CommandBuffer* pCmd, RenderInfo& info);

}  // namespace nn::vfx
