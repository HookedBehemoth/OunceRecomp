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

class StripeAResource;

/// One stripe through the emitter's particles (the renderer of StripeAResource; vtable +0x2b0 OnCopy f_81299720,
/// +0x2b8 Draw f_8129a130, +0x340 OnStart f_81298aa0, +0x360 OnCalc f_81299400, +0x368 OnPostCalc f_812996a0,
/// +0x380 OnParticleInit f_81299120, +0x388 OnParticleCalc f_81299380). Its points follow it in the emitter's
/// memory (the resource's renderer size)
class StripeARenderer final : public Renderer {
public:
    bool OnStart(RendererStartInfo& info) override;
    void OnCalc(f32 step, RendererCalcInfo& info) override;
    void OnPostCalc(f32 step, RendererPostCalcInfo& info) override;
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    /// f_81299720: the frame's vertices
    void OnCopy(s32 copy) override;
    /// f_812989d0: its buffers finalized, its point arrays forgotten (the memory is the emitter's)
    void OnFinalize(const ModuleDestroyInfo& info) override;
    void Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasPostCalcEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

    TemporaryBuffer vertices{};                      // +0x1a0
    TemporaryBuffer drawBlocks{};                    // +0x230: two copies of 0x10 bytes (u32 0 / u32 1)
    StripeAResource* pStripeResource = nullptr;      // +0x2c0 (set by the resource's CreateRenderer)
    StripePoint* pPoints = nullptr;                  // +0x2c8: sorted, what the vertices are made of
    s32 usedPointCount = 0;
    s32 pointCapacity = 0;
    u8 isPointsSetUp = 0;                            // +0x2d8
    u8 isPointsFreeNeeded = 0;
    u8 reserved2da[6] = {};
    StripePoint* pSourcePoints = nullptr;            // +0x2e0: by particle
    u32 sourcePointCount = 0;
    s32 sourcePointCapacity = 0;
    u8 isSourcePointsSetUp = 0;                      // +0x2f0
    u8 isSourcePointsFreeNeeded = 0;
    u8 reserved2f2[6] = {};
    s32 pointCount = 0;                              // +0x2f8: the emitter's live particles
    s32 vertexCount = 0;
    u32 maxVertexCount = 0;                          // +0x300
    s32 particleCapacity = 0;
    u8 reserved308[8] = {};
    nn::util::Float4 setMatrix[4] = {};              // +0x310: the set's matrix (columns)
    nn::util::Float4 frameMatrix[4] = {};            // +0x350: the emitter's scaled rotation, its translation
    nn::util::Float3 emitterPosition;                // +0x390
    u8 reserved39c[4] = {};
    nn::util::Float3 normal;                         // +0x3a0: the frame matrix's second column
    u8 reserved3ac[4] = {};
    const s32* pCalculationType = nullptr;           // +0x3b0
    const s32* pOptionType = nullptr;                // 1: a second stripe across the first
    const s32* pTexturingType = nullptr;
    const s32* pDivisionCount = nullptr;             // +0x3c8
    const StripeConnection* pConnection = nullptr;   // +0x3d0
    const f32* pStartingPointAlpha = nullptr;
    const f32* pEndPointAlpha = nullptr;
    const nn::util::Float3* pScale = nullptr;        // +0x3e8
    const nn::util::Float3* pScaleRandomness = nullptr;
    const s32* pFollowType = nullptr;                // +0x3f8

private:
    struct Vertex;
    /// f_81299190: the matrix a particle's position goes through (columns)
    nn::util::MatrixColumnMajor4x3f CalcPointMatrix(const ParticleAccessor& particle, const ParticleCalcInfo& info) const;
    void AddVertex(Vertex* pVertices, const nn::util::Float3& position, f32 width, const nn::util::Float3& tangent);
    void AddCurve(Vertex* pVertices, const nn::util::Float3& begin, const nn::util::Float3& end, f32 width,
                  const nn::util::Float3& beginTangent, const nn::util::Float3& endTangent, s32 divisionCount);
    void AddConnection(Vertex* pVertices, s32 last, s32 divisionCount);
    void AddSegments(Vertex* pVertices, s32 last, s32 divisionCount);
    bool IsConnected() const;
};
static_assert(sizeof(StripeARenderer) == 0x400);
static_assert(NN_OFFSETOF(StripeARenderer, vertices) == 0x1a0);
static_assert(NN_OFFSETOF(StripeARenderer, drawBlocks) == 0x230);
static_assert(NN_OFFSETOF(StripeARenderer, pStripeResource) == 0x2c0);
static_assert(NN_OFFSETOF(StripeARenderer, isPointsSetUp) == 0x2d8);
static_assert(NN_OFFSETOF(StripeARenderer, pSourcePoints) == 0x2e0);
static_assert(NN_OFFSETOF(StripeARenderer, isSourcePointsSetUp) == 0x2f0);
static_assert(NN_OFFSETOF(StripeARenderer, pointCount) == 0x2f8);
static_assert(NN_OFFSETOF(StripeARenderer, maxVertexCount) == 0x300);
static_assert(NN_OFFSETOF(StripeARenderer, setMatrix) == 0x310);
static_assert(NN_OFFSETOF(StripeARenderer, frameMatrix) == 0x350);
static_assert(NN_OFFSETOF(StripeARenderer, emitterPosition) == 0x390);
static_assert(NN_OFFSETOF(StripeARenderer, normal) == 0x3a0);
static_assert(NN_OFFSETOF(StripeARenderer, pCalculationType) == 0x3b0);
static_assert(NN_OFFSETOF(StripeARenderer, pDivisionCount) == 0x3c8);
static_assert(NN_OFFSETOF(StripeARenderer, pFollowType) == 0x3f8);

/// A StripeB's or StripeC's points: a ring of the particle's last places
struct StripeBPoint {
    nn::util::Float3 position;
    f32 unk0c = 0.0f;                    // 1.0f
    nn::util::Float3 velocity;           // +0x10: it drifts by it (the history's wave, then its acceleration)
    nn::util::Float3 direction;          // +0x1c
    nn::util::Float3 secondDirection;    // +0x28
    f32 birthTime = 0.0f;                // +0x34: the emitter's time it was added at
    f32 distance = 0.0f;                 // +0x38: along the stripe, from its newest point
};
static_assert(sizeof(StripeBPoint) == 0x3c);
static_assert(NN_OFFSETOF(StripeBPoint, velocity) == 0x10);
static_assert(NN_OFFSETOF(StripeBPoint, birthTime) == 0x34);

struct StripeCPoint {
    nn::util::Float3 position;
    f32 unk0c = 0.0f;                    // 1.0f
    nn::util::Float3 direction;          // +0x10
    nn::util::Float3 secondDirection;    // +0x1c
    f32 birthTime = 0.0f;                // +0x28: the emitter's time it was added at
};
static_assert(sizeof(StripeCPoint) == 0x2c);
static_assert(NN_OFFSETOF(StripeCPoint, birthTime) == 0x28);

template <typename Point>
struct ParticleStripe {
    s32 particleIndex = -1;   // -1: none
    u32 lifespan = 0;         // the particle's (OnParticleInit, and each point it adds)
    f32 birthTime = 0.0f;     // +0x08: the emitter's time at its birth
    nn::util::Float4 random;  // +0x0c: the particle's random0..3
    nn::util::Float3 scale;   // +0x1c: the emitter's, by the particle's randoms and the scale randomness
    s32 firstPoint = 0;       // +0x28: the oldest point
    s32 nextPoint = 0;        // +0x2c: where the next point goes
    s32 pointCount = 0;       // +0x30
    u8 isDrawn = 0;           // +0x34: alive
    u8 isDying = 0;           // +0x35: its particle is gone; its points go one a frame
    u8 reserved36[2] = {};
    Point* pPoints = nullptr;
    s32 pointArrayCount = 0;   // +0x40
    s32 pointArrayCapacity = 0;
    u8 isPointsSetUp = 0;      // +0x48
    u8 isPointsFreeNeeded = 0;
    u8 reserved4a[6] = {};
};
static_assert(sizeof(ParticleStripe<StripeBPoint>) == 0x50);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, scale) == 0x1c);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, nextPoint) == 0x2c);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, isDying) == 0x35);
static_assert(NN_OFFSETOF(ParticleStripe<StripeBPoint>, pPoints) == 0x38);

/// A vertex of a StripeB or StripeC in the buffer
struct StripeVertex {
    nn::util::Float3 position;
    f32 unk0c;
    nn::util::Float3 direction;
    f32 birthTime;          // the point's
    nn::util::Float3 secondDirection;
    f32 distance;           // the StripeB point's; 0 for a StripeC
};
static_assert(sizeof(StripeVertex) == 0x30);

/// What comes before a stripe's vertices in the buffer
struct StripeHeader {
    nn::util::Float4 random;   // the stripe's (ParticleStripe)
    nn::util::Float3 scale;
    s32 vertexCount;
    s32 maxVertexCount;
    u32 lifespan;
    u32 isDying;
    f32 birthTime;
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
    void Draw(NvnCommandBufferObject* pNvnCommands, const TemporaryBuffer& vertices, s32 copy, s8 slot, bool isCrossed) const;

private:
    void WriteVertices(StripeVertex* pOut, const ParticleStripe<Point>& stripe) const;
};

/// A stripe for each particle, with its history of places (HistoricalStripe2)
class StripeBRenderer final : public Renderer {
public:
    bool OnStart(RendererStartInfo& info) override;                                  // f_812a1020
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;   // f_812a1770
    bool OnFinishCheck(RendererPostCalcInfo& info) override;                         // f_812a3d60
    void OnRestart(RendererCalcInfo& info) override;                                  // f_812a4600
    void OnCopy(s32 copy) override;                                                   // f_812a3dc0: the frame's vertices
    void OnFinalize(const ModuleDestroyInfo& info) override;                          // f_812a0e20
    void Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) override;              // f_812a4420
    void OnPostCalc(f32 step, RendererPostCalcInfo& info) override;                    // f_812a1880
    bool HasStartEvent() const override { return true; }
    bool HasPostCalcEvent() const override { return true; }
    bool HasFinishEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasRestartEvent() const override { return true; }

    RendererResource* pStripeResource = nullptr;   // +0x1a0
    TemporaryBuffer vertices{};                    // +0x1a8
    ParticleStripe<StripeBPoint>* pStripes = nullptr;   // +0x238: a ring
    u32 stripeCount = 0;
    s32 stripeCapacity = 0;
    u8 isStripesSetUp = 0;                         // +0x248
    u8 isStripesFreeNeeded = 0;
    u8 reserved24a[6] = {};
    const s32* pCalculationType = nullptr;         // +0x250
    const u8* pIsPerfectlyFollowEmitterEnabled = nullptr;
    const s32* pOptionType = nullptr;              // +0x260: 1: a second stripe across the first
    const s32* pDivisionCount = nullptr;
    const f32* pInitialRateOfHistory = nullptr;    // +0x270
    const nn::util::Float3* pHistoryChangePeriod = nullptr;
    const f32* pDirectionChangeRatio = nullptr;
    const nn::util::Float3* pHistoryAcceleration = nullptr;
    const f32* pHistoryAirResistance = nullptr;
    const nn::util::Float3* pScale = nullptr;
    const nn::util::Float3* pScaleRandomness = nullptr;
    const s32* pFollowType = nullptr;
    s32 maxPointCount = 0;                         // StripeLength: a stripe's points
    s32 particleStripeCount = 0;
    s32 maxVertexCount = 0;
    u32 firstStripe = 0;
    u32 endStripe = 0;                             // the next stripe a particle takes
    u8 reserved2c4[0xc] = {};
    nn::util::Float4 lastMatrix[4] = {};           // +0x2d0: the emitter's matrix last frame (in PostCalc: its change)

private:
    ParticleStripeList<StripeBPoint> GetList() const;
    template <typename Renderer>
    friend bool StartParticleStripes(Renderer& renderer, RendererStartInfo& info, std::string_view bufferName, bool shortenToLifespan);
};
static_assert(sizeof(StripeBRenderer) == 0x310);
static_assert(NN_OFFSETOF(StripeBRenderer, pStripes) == 0x238);
static_assert(NN_OFFSETOF(StripeBRenderer, pCalculationType) == 0x250);
static_assert(NN_OFFSETOF(StripeBRenderer, pOptionType) == 0x260);
static_assert(NN_OFFSETOF(StripeBRenderer, pScale) == 0x298);
static_assert(NN_OFFSETOF(StripeBRenderer, pFollowType) == 0x2a8);
static_assert(NN_OFFSETOF(StripeBRenderer, maxPointCount) == 0x2b0);
static_assert(NN_OFFSETOF(StripeBRenderer, endStripe) == 0x2c0);
static_assert(NN_OFFSETOF(StripeBRenderer, lastMatrix) == 0x2d0);

/// A stripe for each particle (HistoricalStripe1)
class StripeCRenderer final : public Renderer {
public:
    bool OnStart(RendererStartInfo& info) override;                                  // f_812a6bc0
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;   // f_812a71e0
    bool OnFinishCheck(RendererPostCalcInfo& info) override;                         // f_812a8760
    void OnRestart(RendererCalcInfo& info) override;                                  // f_812a8fa0
    void OnCopy(s32 copy) override;                                                   // f_812a87c0: the frame's vertices
    void OnFinalize(const ModuleDestroyInfo& info) override;                          // f_812a69c0
    void Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) override;              // f_812a8dc0
    void OnPostCalc(f32 step, RendererPostCalcInfo& info) override;                    // f_812a72e0
    bool HasStartEvent() const override { return true; }
    bool HasPostCalcEvent() const override { return true; }
    bool HasFinishEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasRestartEvent() const override { return true; }

    RendererResource* pStripeResource = nullptr;   // +0x1a0
    TemporaryBuffer vertices{};                    // +0x1a8
    ParticleStripe<StripeCPoint>* pStripes = nullptr;   // +0x238: a ring
    u32 stripeCount = 0;
    s32 stripeCapacity = 0;
    u8 isStripesSetUp = 0;                         // +0x248
    u8 isStripesFreeNeeded = 0;
    u8 reserved24a[6] = {};
    const s32* pCalculationType = nullptr;         // +0x250
    const u8* pIsPerfectlyFollowEmitterEnabled = nullptr;
    const s32* pOptionType = nullptr;              // +0x260: 1: a second stripe across the first
    const s32* pDivisionCount = nullptr;
    const nn::util::Float3* pScale = nullptr;
    const nn::util::Float3* pScaleRandomness = nullptr;
    const s32* pFollowType = nullptr;
    s32 maxPointCount = 0;                         // StripeLength: a stripe's points
    s32 particleStripeCount = 0;
    s32 maxVertexCount = 0;
    u32 firstStripe = 0;
    u32 endStripe = 0;                             // the next stripe a particle takes
    u8 reserved29c[4] = {};
    nn::util::Float4 lastMatrix[4] = {};           // +0x2a0: the emitter's matrix last frame (in PostCalc: its change)

private:
    ParticleStripeList<StripeCPoint> GetList() const;
    template <typename Renderer>
    friend bool StartParticleStripes(Renderer& renderer, RendererStartInfo& info, std::string_view bufferName, bool shortenToLifespan);
};
static_assert(sizeof(StripeCRenderer) == 0x2e0);
static_assert(NN_OFFSETOF(StripeCRenderer, pStripes) == 0x238);
static_assert(NN_OFFSETOF(StripeCRenderer, pScale) == 0x270);
static_assert(NN_OFFSETOF(StripeCRenderer, pFollowType) == 0x280);
static_assert(NN_OFFSETOF(StripeCRenderer, maxPointCount) == 0x288);
static_assert(NN_OFFSETOF(StripeCRenderer, endStripe) == 0x298);
static_assert(NN_OFFSETOF(StripeCRenderer, lastMatrix) == 0x2a0);

/// Binds what a stripe's draw needs but its vertices (f_81297ea0, f_812a0360, f_812a5f20)

}  // namespace nn::vfx
