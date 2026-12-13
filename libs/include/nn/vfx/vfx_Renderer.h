#pragma once

#include "engine/engine_Boundary.h"
#include <string_view>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_ParticleAttribute.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {

enum class AttributeType : s32;   // vfx_System.h
class DrawModule;
struct DrawModuleCreateInfo;
struct ModuleDestroyInfo;
struct RendererCreateInfo;
struct RendererCalcInfo;
struct RendererPostCalcInfo;
struct ParticleAttributeBuffer;
struct ParticleLifeSlot;
struct ParticleCpuSlot;
class System;
class EmitterSet;
class Emitter;
struct ComputeInfo;

struct CameraBlock {
    f32 view[3][4] = {};
    f32 projection[4][4] = {};
    f32 eye[3] = {};
    f32 width = 0.0f;
    f32 height = 0.0f;
    f32 nearPlane = 0.0f;
    f32 farPlane = 0.0f;
    f32 value8c = 0.0f;
    f32 value90 = 0.0f;
    f32 value94 = 0.0f;
    f32 value98 = 0.0f;
    f32 value9c = 0.0f;
    const void* pCameraExtra = nullptr;
    s32 cullPlaneSetIndex = -1;   // the view record's plane set the gsys eset cull tests (-1: none)
    u32 reservedAc = 0;
    void* pGfxContext = nullptr;
    u32 viewIndex = 0;
    u32 method = 0;
    u32 variation = 0;
    s32 viewKind = 0;             // gsys's view kind (1..4) of a per-view draw, else 0
    nn::gfx::DescriptorSlot texture{};
    s32 targetD0 = 0;
    s32 targetD4 = 0;
    u64 reservedD8 = 0;
    const void* pGroups = nullptr;
    void* pPassContext = nullptr;
    union {
        u64 reservedF0 = 0;
        const void* pUserData;
    };
};
static_assert(NN_OFFSETOF(CameraBlock, eye) == 0x70);
static_assert(NN_OFFSETOF(CameraBlock, pCameraExtra) == 0xa0);
static_assert(NN_OFFSETOF(CameraBlock, pGfxContext) == 0xb0);
static_assert(NN_OFFSETOF(CameraBlock, variation) == 0xc0);
static_assert(NN_OFFSETOF(CameraBlock, pPassContext) == 0xe8);
static_assert(sizeof(CameraBlock) == 0xf8);

// The shaders' NnVfx3ViewParam block (0x200 bytes) and its hash. The matrices are stored as columns of four (the view's
// and the inverse view's w row 0, 0, 0, 1).
struct ViewParam {
    nn::util::Float3 eyePosition = {};                       // +0x00: the inverse view's translation
    u32 viewIndex = 0;                                       // +0x0c: the caller's (Build leaves it)
    nn::util::Float3 viewDirection = {};                     // +0x10: -(view row 2) normalized (zero for length 0)
    u32 reserved01c = 0;                                     // +0x1c: Build leaves it
    f32 nearPlane = 0.1f;                                    // +0x20
    f32 farPlane = 1000.0f;                                  // +0x24
    s32 viewportWidth = 0;                                   // +0x28
    s32 viewportHeight = 0;                                  // +0x2c
    f32 scale = 0.0f;                                        // +0x30: Finish's (the System's value, pi / 2 by default)
    f32 fovY = 0.0f;                                         // +0x34: Finish's
    f32 aspect = 0.0f;                                       // +0x38: width / height
    f32 epsilon = 0.001f;                                    // +0x3c: Build leaves it
    nn::util::MatrixColumnMajor4x4f view = {};               // +0x40
    nn::util::MatrixColumnMajor4x4f projection = {};         // +0x80
    nn::util::MatrixColumnMajor4x4f viewProjection = {};     // +0xc0: projection * view
    nn::util::MatrixColumnMajor4x4f inverseView = {};        // +0x100
    nn::util::MatrixColumnMajor4x4f inverseProjection = {};  // +0x140
    nn::util::MatrixColumnMajor4x4f inverseViewProjection = {};  // +0x180
    nn::util::MatrixColumnMajor4x4f inverseViewRotation = {};    // +0x1c0: the inverse of the view without translation
    u64 blockHash = 0;                                       // +0x200: the hash of the 0x200 bytes before it

    void InitializeDefaults();
    /// The block from the view (columns, affine), the projection, the viewport and the clip planes, then its hash
    void Build(s32 width, s32 height, const nn::util::MatrixColumnMajor4x3f& viewMatrix,
               const nn::util::MatrixColumnMajor4x4f& projectionMatrix, f32 nearValue, f32 farValue);
    /// Sets scale and fovY and hashes the block again
    void Finish(f32 scaleValue, f32 fovYValue);
};
static_assert(NN_OFFSETOF(ViewParam, viewIndex) == 0x0c);
static_assert(NN_OFFSETOF(ViewParam, viewDirection) == 0x10);
static_assert(NN_OFFSETOF(ViewParam, nearPlane) == 0x20);
static_assert(NN_OFFSETOF(ViewParam, viewportWidth) == 0x28);
static_assert(NN_OFFSETOF(ViewParam, scale) == 0x30);
static_assert(NN_OFFSETOF(ViewParam, aspect) == 0x38);
static_assert(NN_OFFSETOF(ViewParam, view) == 0x40);
static_assert(NN_OFFSETOF(ViewParam, projection) == 0x80);
static_assert(NN_OFFSETOF(ViewParam, viewProjection) == 0xc0);
static_assert(NN_OFFSETOF(ViewParam, inverseView) == 0x100);
static_assert(NN_OFFSETOF(ViewParam, inverseProjection) == 0x140);
static_assert(NN_OFFSETOF(ViewParam, inverseViewProjection) == 0x180);
static_assert(NN_OFFSETOF(ViewParam, inverseViewRotation) == 0x1c0);
static_assert(NN_OFFSETOF(ViewParam, blockHash) == 0x200);
static_assert(sizeof(ViewParam) == 0x208);

struct BindCache {
    u64 viewHash = 0;
    u32 viewSlot0 = ~0u;
    u32 viewSlot1 = ~0u;
    nn::gfx::DescriptorSlot textureAId{~0ull};
    u32 textureASlot0 = ~0u;
    u32 textureASlot1 = ~0u;
    nn::gfx::DescriptorSlot textureBId{~0ull};
    u32 textureBSlot0 = ~0u;
    u32 textureBSlot1 = ~0u;
};
static_assert(sizeof(BindCache) == 0x30);

// The system's textures and samplers every draw binds (the renderer's texture A / B / C slot pairs): A and B are
// per core (System +0x900 / +0x918 [core]), C and the samplers are the system's (+0x8a8, +0x8b0, +0x8b8).
struct SystemTextureSet {
    nn::gfx::DescriptorSlot textureA{};
    nn::gfx::DescriptorSlot textureB{};
    nn::gfx::DescriptorSlot textureC{};
    nn::gfx::DescriptorSlot samplerAB{};
    nn::gfx::DescriptorSlot samplerC{};
};
static_assert(sizeof(SystemTextureSet) == 0x28);

struct RenderInfo {
    SystemTextureSet textures{};
    u64 methodMask = 0;
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pEmitterField1f8 = nullptr;   // &emitter->m_AttributeBuffer (a ParticleAttributeBuffer)
    ParticleLifeSlot* const* pEmitterField970 = nullptr;   // &emitter->m_pLifeSlots
    ParticleCpuSlot* const* pEmitterField988 = nullptr;   // &emitter->m_pCpuSlots
    CameraBlock* pCamera = nullptr;
    BindCache cache{};
    s32 drawPass = 0;
    s32 core = 0;
    s32 rendererPass = -1;
    s32 variation = 0;
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 reservedC4 = 0;
    CoreSortRunStorage* pSortRunStorage = nullptr;
};
static_assert(NN_OFFSETOF(RenderInfo, pCamera) == 0x68);
static_assert(NN_OFFSETOF(RenderInfo, cache) == 0x70);
static_assert(NN_OFFSETOF(RenderInfo, rendererPass) == 0xa8);
static_assert(NN_OFFSETOF(RenderInfo, pSortRunStorage) == 0xc8);
static_assert(sizeof(RenderInfo) == 0xd0);

struct SortRuns {
    u8* pBuffer = nullptr;
    s32 liveCount = 0;
    u32 capacity = 0;
    u16 stride = 1;
    u8 pad12[6] = {};
};
static_assert(NN_OFFSETOF(SortRuns, liveCount) == 0x08);
static_assert(NN_OFFSETOF(SortRuns, capacity) == 0x0c);
static_assert(NN_OFFSETOF(SortRuns, stride) == 0x10);

// One particle of a sorted draw order (the SortRuns buffer): its sort key and particle record
struct SortRunEntry {
    f32 key;
    s32 index;
};
static_assert(sizeof(SortRunEntry) == 8);

// How a particle renderer orders its particles (the word Renderer +0x218 points at; 0: unsorted)
enum ParticleSortKind : s32 {
    ParticleSortKind_ValueDescending = 1,   // by the emitter's sort value, larger first (ties: lower record first)
    ParticleSortKind_Depth = 2,             // by the depth through the view's depth columns, smaller first
    ParticleSortKind_ValueAscending = 3,    // by the emitter's sort value, smaller first (ties: lower record first)
    ParticleSortKind_Callback = 4,          // the system's particle sort callback (System +0x938)
};

// What a particle's matrix follows (the word Renderer +0x200 points at; ParticleRenderer::CalcParticleMatrix)
enum EmitterFollowType : s32 {
    EmitterFollowType_All = 0,       // the emitter's matrix now
    EmitterFollowType_None = 1,      // the emitter matrix the particle kept (its attribute rows)
    EmitterFollowType_PosOnly = 2,   // the kept matrix's axes at the emitter's position now
};

struct TextureBindArgs {
    System* pSystem = nullptr;
    CameraBlock* pCamera = nullptr;
    s32 core = 0;
    u32 pad14 = 0;
};
static_assert(NN_OFFSETOF(TextureBindArgs, pCamera) == 0x08);
static_assert(NN_OFFSETOF(TextureBindArgs, core) == 0x10);

using TextureBindCallback = void (*)(nn::gfx::CommandBuffer* pCmd, nn::gfx::ShaderStage stage, s32 slot,
                                     nn::gfx::DescriptorSlot texture, nn::gfx::DescriptorSlot sampler,
                                     TextureBindArgs& args);

struct ParticleAccessor;
struct EmitBatchInfo;
struct EmitShapeInfo;
struct ParticleInitInfo;
struct ParticleKillInfo;
struct ModuleCalcInfo;
struct ModuleCalcBeginInfo;
struct ModulePostCalcInfo;
struct ModuleFinishInfo;
struct ModuleRestartInfo;
struct RendererCalcInfo;
struct RendererPostCalcInfo;
struct ParticlePreCalcInfo;
struct ParticleCalcInfo;
struct EmitterStateInfo;
struct GpuWriteInfo;
enum EmitterState : s32;
struct FloatChannelRef;
struct Float2ChannelRef;
struct Float3ChannelRef;
struct IntChannelRef;
struct ParticleAttributeRef;
struct ModuleCreateInfo;
struct ModuleInitInfo;
struct ModuleStartInfo;
struct AttributeBindInfo;
struct RendererInitInfo;
struct RendererStartInfo;
struct RendererSecondStartInfo;
struct EmitterListEntry;
class ModuleResource;

// An event a module or a renderer can have: its bit in the event mask (the 64 bits from +0x08)
enum ModuleEvent : u32 {
    ModuleEvent_Init = 0,
    ModuleEvent_Start = 1,
    ModuleEvent_AttributeBind = 2,
    ModuleEvent_Unk3 = 3,
    ModuleEvent_CalcBegin = 4,
    ModuleEvent_Calc = 5,
    ModuleEvent_PostCalc = 6,
    ModuleEvent_Unk7 = 7,
    ModuleEvent_Finish = 8,
    ModuleEvent_ParticleInit = 9,
    ModuleEvent_ParticlePreCalc = 10,
    ModuleEvent_ParticleCalc = 11,
    ModuleEvent_ParticleKill = 12,
    ModuleEvent_GpuWrite = 13,
    ModuleEvent_Compute = 14,   // a GPU emitter's dispatch (a module's list +0x668: the CPU particles do not walk it)
    ModuleEvent_State = 15,
    ModuleEvent_Unk16 = 16,
    ModuleEvent_EmitCount = 17,
    ModuleEvent_EmitBatch = 18,
    ModuleEvent_EmitShape = 19,
    ModuleEvent_GpuWriteSecond = 34,
    ModuleEvent_Copy = 35,
    ModuleEvent_Restart = 36,
};

// The particle events a module or a renderer has (its byte +0x09)
enum ParticleEvent : u8 {
    ParticleEvent_Finish = 1u << 0,   // the emitter's end
    ParticleEvent_Init = 1u << 1,
    ParticleEvent_Kill = 1u << 4,
};

// The emitter events a module or a renderer has: its byte +0x08, and its byte +0x0c
enum CalcEvent : u8 {
    CalcEvent_Begin = 1u << 4,
};
enum RestartEvent : u8 {
    RestartEvent_Restart = 1u << 4,
};

// The batch events a module has (its byte +0x0a)
enum EmitEvent : u8 {
    EmitEvent_Count = 1u << 1,
    EmitEvent_Batch = 1u << 2,
    EmitEvent_Shape = 1u << 3,
};

class Module {
public:
    virtual void OnCalc(f32 step, ModuleCalcInfo&) {}
    virtual void OnCalcBegin(f32 step, ModuleCalcBeginInfo&) {}
    virtual void OnPostCalc(f32 step, ModulePostCalcInfo&) {}
    // A CPU particle's frame, first the event 10 list (engine slot +0x360), then the event 11 list (+0x368); the
    // renderers' come after both
    virtual void OnParticlePreCalc(f32 step, ParticleAccessor&, ParticlePreCalcInfo&) {}
    virtual void OnParticleCalc(f32 step, ParticleAccessor&, ParticleCalcInfo&) {}
    virtual bool OnFinishCheck(ModuleFinishInfo&) { return true; }   // false: not yet
    virtual void OnRestart(ModuleRestartInfo&) {}
    virtual EmitterState OnStateCheck(f32 step, EmitterStateInfo&) { return EmitterState(0); }
    virtual void OnGpuWrite(GpuWriteInfo&) {}
    virtual void OnEmitBatch(EmitBatchInfo&, s32 count) {}
    virtual s32 ModifyEmitCount(EmitBatchInfo&, s32 count) { return count; }
    // A new particle's position (added to the other shapes') and direction (the last shape's counts); false: none
    virtual bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo&) {
        return true;
    }
    virtual bool OnParticleInit(ParticleAccessor&, ParticleInitInfo&) { return true; }   // false: the particle dies
    virtual void OnParticleKill(ParticleAccessor&, ParticleKillInfo&) {}

    // f_80875f90: its emitter and resource, then its own setup (OnCreate). false: no module
    bool Init(ModuleResource& resource, ModuleCreateInfo& info);
    /// f_8124df00 (+0x298): its own end (OnFinalize), then no emitter and no resource
    void Finalize(const ModuleDestroyInfo& info);
    bool IsAllocatorGiven() const { return m_IsAllocatorGiven != 0; }   // f_82be7370 (+0x2a8)
    s32 GetPriority() const;                                            // the modules' order: smaller first (f_8124df90)
    ModuleResource* GetResource() const { return m_pResource; }         // f_8124df60
    Emitter* GetEmitter() const { return m_pEmitter; }
    std::string_view GetName() const;                                   // its resource's (f_8124df80)
    // Its values: "<its resource's name>/<name>" among its emitter's (f_8124e380 ...). The result stays null when there
    // is none.
    FindResult FindFloat(const f32** ppOut, std::string_view name);
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name);
    FindResult FindInt(const s32** ppOut, std::string_view name);
    FindResult FindBool(const u8** ppOut, std::string_view name);
    FindResult FindWritableFloat(f32** ppOut, std::string_view name);
    FindResult FindWritableFloat4(nn::util::Float4** ppOut, std::string_view name);   // f_8124ecb0 (+0x1b8)
    // A particle value of one type: the engine has one finder for each (vtable +0x88 Float f_8124f0a0, +0x90 Float2,
    // +0x98 Float3, +0xa0 Float4 f_8124f340, +0xa8 Matrix, +0xb0 Int f_8124f500, +0xb8 Bool)
    FindResult FindParticleValue(ParticleAttributeRef* pOut, std::string_view name, AttributeType type);
    // Its animated values by id, among its emitter's (f_81250300, f_81250340, f_81250350, f_8124f710); unchanged when
    // there is none
    void FindFloatChannel(FloatChannelRef* pOut, u64 id);
    void FindFloat3Channel(Float3ChannelRef* pOut, u64 id);
    FindResult FindFloat3Channel(Float3ChannelRef* pOut, std::string_view name);   // f_8124fea0
    void FindIntChannel(IntChannelRef* pOut, u64 id);
    void FindParticleInt(ParticleAttributeRef* pOut, u64 id);
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name);   // f_8124f500 (its vtable +0xb0)
    virtual bool OnCreate(ModuleResource&, ModuleCreateInfo&) { return true; }   // false: no module
    virtual bool OnInit(ModuleInitInfo&) { return true; }               // false: the emitter ends
    virtual bool OnStart(ModuleStartInfo&) { return true; }             // false: the emitter ends
    virtual void OnAttributeBind(AttributeBindInfo&) {}
    virtual void OnFinalize(const ModuleDestroyInfo&) {}                // +0x478 (f_8124df50)
    /// A GPU emitter's dispatch (+0x380, the base's f_8124e1f0 is empty); over the event 14 list
    virtual void OnCompute(nn::gfx::CommandBuffer*, ComputeInfo&) {}
    virtual bool IsEmissionReplaced() const { return false; }           // the emitter's own rate does not count (?)
    virtual s32 ListEntries(EmitterListEntry* pOut) { return 0; }       // returns how many
    // Which events it has
    virtual bool HasInitEvent() const { return false; }
    virtual bool HasStartEvent() const { return false; }
    virtual bool HasAttributeBindEvent() const { return false; }
    virtual bool HasUnk3Event() const { return false; }
    virtual bool HasCalcBeginEvent() const { return false; }
    virtual bool HasCalcEvent() const { return false; }
    virtual bool HasPostCalcEvent() const { return false; }
    virtual bool HasUnk7Event() const { return false; }
    virtual bool HasFinishEvent() const { return false; }
    virtual bool HasParticleInitEvent() const { return false; }
    virtual bool HasParticlePreCalcEvent() const { return false; }
    virtual bool HasParticleCalcEvent() const { return false; }
    virtual bool HasParticleKillEvent() const { return false; }
    virtual bool HasGpuWriteEvent() const { return false; }
    virtual bool HasComputeEvent() const { return false; }
    virtual bool HasStateEvent() const { return false; }
    virtual bool HasUnk16Event() const { return false; }
    virtual bool HasEmitCountEvent() const { return false; }
    virtual bool HasEmitBatchEvent() const { return false; }
    virtual bool HasEmitShapeEvent() const { return false; }
    virtual bool HasRestartEvent() const { return false; }

    /// Asks for each event whether it has it. Returns the event mask.
    u64 CollectEvents();
    bool HasParticleEvent(ParticleEvent hook) const { return (m_ParticleEvents & hook) != 0; }
    bool HasCalcEvent(CalcEvent event) const { return (m_CalcEvents & event) != 0; }
    bool HasRestartEvent(RestartEvent event) const { return (m_RestartEvents & event) != 0; }
    u64 GetEventMask() const {
        return m_CalcEvents | u64(m_ParticleEvents) << 8 | u64(m_EmitEvents) << 16 | u64(m_Reserved0b) << 24 |
               u64(m_RestartEvents) << 32;
    }
    void SetEventMask(u64 mask) {
        m_CalcEvents = static_cast<u8>(mask);
        m_ParticleEvents = static_cast<u8>(mask >> 8);
        m_EmitEvents = static_cast<u8>(mask >> 16);
        m_Reserved0b = static_cast<u8>(mask >> 24);
        m_RestartEvents = static_cast<u8>(mask >> 32);
        for (u8& event : m_Reserved0d) event = 0;
    }
    bool HasEvent(ModuleEvent event) const { return (GetEventMask() >> event & 1) != 0; }
    bool HasEmitEvent(EmitEvent hook) const { return (m_EmitEvents & hook) != 0; }

    /// The destructor of a module made in the emitter's memory (vtable +0x00): nothing is freed
    void DestroyInPlace() { this->~Module(); }

protected:
    virtual ~Module() = default;

    u8 m_CalcEvents = 0;       // +0x08 (CalcEvent)
    u8 m_ParticleEvents = 0;   // +0x09 (ParticleEvent)
    u8 m_EmitEvents = 0;       // +0x0a (EmitEvent)
    u8 m_Reserved0b = 0;
    u8 m_RestartEvents = 0;    // +0x0c (RestartEvent)
    u8 m_Reserved0d[3] = {};
    u64 m_Unk10 = 0;                         // +0x10: cleared by Init (?)
    Emitter* m_pEmitter = nullptr;           // +0x18
    ModuleResource* m_pResource = nullptr;   // +0x20
    u8 m_IsInitialized = 0;                  // +0x28: OnCreate's result
    u8 m_IsAllocatorGiven = 0;               // +0x29: made in the emitter's memory

    friend struct ModuleLayoutAssert;
};
static_assert(sizeof(Module) == 0x30);

struct ModuleLayoutAssert {
    static_assert(NN_OFFSETOF(Module, m_ParticleEvents) == 0x09);
    static_assert(NN_OFFSETOF(Module, m_EmitEvents) == 0x0a);
    static_assert(NN_OFFSETOF(Module, m_pEmitter) == 0x18);
    static_assert(NN_OFFSETOF(Module, m_pResource) == 0x20);
    static_assert(NN_OFFSETOF(Module, m_IsAllocatorGiven) == 0x29);
};

struct ModuleList {
    u8* pIndices = nullptr;
    s32 count = 0;
    s32 capacity = 0;
    u8 isCountKept = 0;                // 1: count can change
    u8 isFreeNeeded = 0;               // 1: its allocator frees (a linear one does not)
    u8 reserved12[6] = {};

    s32 size() const { return count > 0 ? count : 0; }
    bool empty() const { return count <= 0; }
    const u8* begin() const { return pIndices; }
    const u8* end() const { return pIndices + size(); }
};
static_assert(sizeof(ModuleList) == 0x18);
static_assert(NN_OFFSETOF(ModuleList, count) == 0x08);

enum class ModuleSlot : u8 {
    Prepare = 5,
    Check = 6,
    CheckCommand = 7,
    ProgramBind = 8,
    DrawSetup = 9,
    AfterDraw = 10,
    PrimitiveOverride = 11,
    InstanceCount = 12,
};

inline bool TestBit64(u64 bits, s32 bit) {
    return ((bits >> (static_cast<u32>(bit) & 63u)) & 1u) != 0;
}

struct SortRunEntry;
struct ParticleSortArgs;
/// The system's particle sort (its +0x938, ParticleSortKind_Callback: vfx_step_write sets vfx_particle_sort_callback)
GUEST_CODE(vfx_particle_sort_callback) void CallParticleSort(engine::GuestCode code, SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs);

class Renderer {
public:
    RendererResource* GetResource() const { return m_pResource; }   // vtable +0x2d0
    ModuleList (&ModuleListsRef())[13] { return m_ModuleLists; }

    /// f_80c32140: its modules and its lists of them, its pass and its variations, from its resource. false: no
    /// renderer
    bool Init(RendererResource& resource, RendererCreateInfo& info);
    /// What a kind of renderer takes from its resource first (vtable +0x540)
    virtual bool OnCreate(RendererResource&, RendererCreateInfo&) { return true; }
    /// f_81251d80 (+0x298): its draw modules finalized and freed, its lists given back, its own end (OnFinalize)
    void Finalize(const ModuleDestroyInfo& info);
    /// What a kind of renderer gives back (vtable +0x548; the base's f_81252360 and the particle renderer's are empty)
    virtual void OnFinalize(const ModuleDestroyInfo&) {}
    bool IsAllocatorGiven() const { return m_IsAllocatorGiven != 0; }   // f_82bea430 (+0x2a8)
    /// A GPU emitter's dispatch (+0x3a0, the base's is empty), then its draw modules' (+0x4f8: list 4, f_81252a40)
    virtual void OnCompute(nn::gfx::CommandBuffer*, ComputeInfo&) {}
    void ComputeModules(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info);

    // Its values: "<its resource's class>/<name>" among its emitter's (vfx_renderer_find_float, vtable +0x18 / +0x28
    // / +0x40 / +0x48), and a particle value by its channel's id (+0xd0)
    FindResult FindFloat(const f32** ppOut, std::string_view name);
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name);
    FindResult FindInt(const s32** ppOut, std::string_view name);
    FindResult FindBool(const u8** ppOut, std::string_view name);
    FindResult FindFloat2(const nn::util::Float2** ppOut, std::string_view name);   // the engine's vtable +0x20
    void FindParticleFloat3(ParticleAttributeRef* pOut, u64 id);
    // A channel's range and animation by the same name (f_81254870 / f_81254a30, its vtable +0x210 / +0x220)
    FindResult FindFloatChannel(FloatChannelRef* pOut, std::string_view name);
    FindResult FindFloat2Channel(Float2ChannelRef* pOut, std::string_view name);   // f_81254950 (+0x218)
    FindResult FindFloat3Channel(Float3ChannelRef* pOut, std::string_view name);
    /// A Float2 among its emitter's values that it writes (f_81253680, +0x1a8)
    FindResult FindWritableFloat2(nn::util::Float2** ppOut, std::string_view name);

    /// The modules' events (vtable +0x4d0 to +0x4f0): the start of those with it, then each list's
    bool StartModules(RendererSecondStartInfo& info);
    void CalcModules(f32 step, RendererCalcInfo& info);
    void PostCalcModules(f32 step, RendererPostCalcInfo& info);
    void WriteModules(GpuWriteInfo& info);
    s32 GetDrawPass() const { return m_DrawPass; }   // vtable +0x3b0
    void SetDrawPass(s32 pass) { m_DrawPass = pass; }   // vtable +0x3b8
    u64 GetMethodMask() const { return m_MethodMask; }
    void SetMethodMask(u64 mask) { m_MethodMask = mask; }

    bool TestFlag(s32 bit) const { return TestBit64(m_FlagBits, bit); }
    void SetFlag(s32 bit, bool enabled) {
        const u64 mask = 1ull << (static_cast<u32>(bit) & 63u);
        if (enabled) m_FlagBits |= mask;
        else m_FlagBits &= ~mask;
    }

    bool HasVariation(s32 variation) const {
        return ((m_VariationBits >> (static_cast<u32>(variation) & 31u)) & 1u) != 0;
    }

    /// The draw of its kind (vtable +0x2b8; the base's f_81252340 draws nothing)
    virtual void Draw(nn::gfx::CommandBuffer*, RenderInfo&) {}
    /// What comes before every draw (vfx_renderer_draw_setup); false: no draw
    bool SetupDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    /// The same as the game's function, the command buffer first (vfx_renderer_draw_setup)
    GUEST_REPLACE(vfx_renderer_draw_setup) static bool SetupDraw(nn::gfx::CommandBuffer* pCmd, Renderer& renderer, RenderInfo& info);
    /// The draw modules' draw events, each over its list (vtable +0x500 to +0x528; the modules' +0x340 to +0x368):
    /// the checks stop at the first false and say true for none
    void PrepareModules(RenderInfo& info);
    bool CheckModules(RenderInfo& info);
    bool CheckCommandModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    void ProgramBindModules(nn::gfx::CommandBuffer* pCmd, const nn::gfx::Shader* pProgram, RenderInfo& info);
    void DrawSetupModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    void AfterDrawModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    /// vfx_renderer_after_draw: the modules' after-draw, then the RendererPost callbacks
    void AfterDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    /// The mesh a module makes, or null
    Primitive* FindModulePrimitive(RenderInfo& info) const;
    s32 ModifyInstanceCount(s32 count, RenderInfo& info) const;

    virtual void OnCopy(s32 copy) {}
    virtual void OnGpuWrite(GpuWriteInfo&) {}
    // The draw methods its emitter is drawn in, and whether it reads the frame / depth buffer (+0x3c0 f_812523f0,
    // +0x3d8 f_81252370, +0x3e0 f_81252380)
    virtual u64 GetCalcMethodMask() { return m_MethodMask; }
    virtual bool HasMaskA0() { return m_UsesFrameBuffer != 0; }
    virtual bool HasMaskA8() { return m_UsesDepthBuffer != 0; }
    virtual void OnCalcBegin(f32 step, RendererCalcInfo&) {}
    virtual void OnCalc(f32 step, RendererCalcInfo&) {}
    virtual void OnPostCalc(f32 step, RendererPostCalcInfo&) {}
    virtual void OnParticleCalc(f32 step, ParticleAccessor&, ParticleCalcInfo&) {}
    virtual bool OnFinishCheck(RendererPostCalcInfo&) { return true; }   // false: not yet
    virtual void OnRestart(RendererCalcInfo&) {}
    virtual bool OnParticleInit(ParticleAccessor&, ParticleInitInfo&) { return true; }   // false: the particle dies
    virtual void OnParticleKill(ParticleAccessor&, ParticleKillInfo&) {}

    s32 GetPriority() const;   // f_812523a0: the renderers' order, smaller first
    virtual bool OnInit(RendererInitInfo&) { return true; }             // false: the emitter ends
    virtual bool OnStart(RendererStartInfo&) { return true; }           // false: the emitter ends
    virtual void OnAttributeBind(AttributeBindInfo&) {}
    virtual s32 ListEntries(EmitterListEntry* pOut) { return 0; }       // returns how many
    // Which events it has
    virtual bool HasInitEvent() const { return false; }
    virtual bool HasStartEvent() const { return false; }
    virtual bool HasAttributeBindEvent() const { return false; }
    virtual bool HasUnk3Event() const { return false; }
    virtual bool HasCalcBeginEvent() const { return false; }
    virtual bool HasCalcEvent() const { return false; }
    virtual bool HasPostCalcEvent() const { return false; }
    virtual bool HasUnk7Event() const { return false; }
    virtual bool HasFinishEvent() const { return false; }
    virtual bool HasParticleInitEvent() const { return false; }
    virtual bool HasParticleCalcEvent() const { return false; }
    virtual bool HasParticleKillEvent() const { return false; }
    virtual bool HasGpuWriteEvent() const { return false; }
    virtual bool HasComputeEvent() const { return false; }
    virtual bool HasCopyEvent() const { return true; }   // f_81252600 (the particle renderer's is false)
    virtual bool HasGpuWriteSecondEvent() const { return m_HasModuleGpuWrite != 0; }   // f_81252610
    virtual bool HasRestartEvent() const { return false; }

    /// Asks for each event whether it has it. Returns the event mask.
    u64 CollectEvents();
    bool HasParticleEvent(ParticleEvent hook) const { return (m_ParticleEvents & hook) != 0; }
    bool HasCalcEvent(CalcEvent event) const { return (m_CalcEvents & event) != 0; }
    bool HasRestartEvent(RestartEvent event) const { return (m_RestartEvents & event) != 0; }
    u64 GetEventMask() const {
        return m_CalcEvents | u64(m_ParticleEvents) << 8 | u64(m_Reserved00a[0]) << 16 | u64(m_Reserved00a[1]) << 24 |
               u64(m_RestartEvents) << 32;
    }
    void SetEventMask(u64 mask) {
        m_CalcEvents = static_cast<u8>(mask);
        m_ParticleEvents = static_cast<u8>(mask >> 8);
        m_Reserved00a[0] = static_cast<u8>(mask >> 16);
        m_Reserved00a[1] = static_cast<u8>(mask >> 24);
        m_RestartEvents = static_cast<u8>(mask >> 32);
        for (u8& event : m_Reserved00d) event = 0;
    }
    bool HasEvent(ModuleEvent event) const { return (GetEventMask() >> event & 1) != 0; }

    /// The destructor of a renderer made in the emitter's memory (vtable +0x00): nothing is freed
    void DestroyInPlace() { this->~Renderer(); }

protected:
    virtual ~Renderer() = default;

    u8 m_CalcEvents = 0;       // +0x08 (CalcEvent)
    u8 m_ParticleEvents = 0;   // +0x09 (ParticleEvent)
    u8 m_Reserved00a[2] = {};
    u8 m_RestartEvents = 0;    // +0x0c (RestartEvent)
    u8 m_Reserved00d[3] = {};
    s32 m_DrawPass = 0;
    u8 m_Reserved014[4] = {};
    u64 m_MethodMask = 0;      // +0x18: the draw methods it is drawn in (vtable +0x3c0 / +0x3c8)
    u8 m_IsInitialized = 0;    // +0x20
    u8 m_UsesFrameBuffer = 0;
    u8 m_UsesDepthBuffer = 0;
    u8 m_HasModuleGpuWrite = 0;   // +0x23: a module has DrawModuleEvent_GpuWrite
    u32 m_VariationBits = 0;
    u64 m_FlagBits = 0;
    DrawModule** m_ppModules = nullptr;   // +0x30
    s32 m_ModuleCount = 0;
    s32 m_ModuleCapacity = 0;
    u8 m_IsModuleArraySetUp = 0;          // +0x40
    u8 m_IsModuleArrayFreeNeeded = 0;
    u8 m_Reserved042[6] = {};
    u64 m_ModuleEventMask = 0;            // +0x48: the modules' events (DrawModuleEvent)
    ModuleList m_ModuleLists[13] = {};    // the modules with each event from DrawModuleEvent_Calc
    Emitter* m_pEmitter = nullptr;        // +0x188: where its values are
    RendererResource* m_pResource = nullptr;
    u8 m_IsAllocatorGiven = 0;            // +0x198: made in the emitter's memory
    u8 m_Reserved199[7] = {};

    friend struct RendererLayoutAssert;
};
static_assert(sizeof(Renderer) == 0x1a0);

class ParticleRenderer : public Renderer {
public:
    bool OnCreate(RendererResource& resource, RendererCreateInfo&) override;   // f_81290f00
    bool OnStart(RendererStartInfo& info) override;                            // vfx_particle_renderer_inst_setup
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    bool HasStartEvent() const override { return true; }          // f_81292110
    bool HasCalcEvent() const override { return true; }           // f_81292120
    bool HasParticleInitEvent() const override { return true; }   // f_81292130
    /// vfx_particle_renderer_inst_draw
    GUEST_REPLACE(vfx_particle_renderer_inst_draw) bool DrawParticles(nn::gfx::CommandBuffer* pCmd, RenderInfo& info);
    void SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo& info);
    // f_81291390 (vfx_ParticleMatrix.cpp): the particle's emitter matrix by the follow type (columns); particle
    // indexes the attribute records
    nn::util::MatrixColumnMajor4x3f CalcParticleMatrix(RenderInfo& info, s32 particle);
    void Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) override { DrawParticles(pCmd, info); }
    bool HasCopyEvent() const override { return false; }   // f_81292100

    const u32*& MeshReadyRef() { return m_pMeshReady; }
    Primitive*& PrimitiveRef() { return m_pPrimitive; }
    const u32*& SortEnabledRef() { return m_pSortEnabled; }
    const s32*& FollowTypeRef() { return m_pFollowType; }
    Primitive* GetPrimitive() const { return m_pPrimitive; }
    bool IsSorted() const { return m_pSortEnabled && *m_pSortEnabled != 0; }

protected:
    ~ParticleRenderer() = default;

    const nn::util::Float3* m_pParticleRotate = nullptr;               // +0x1a0: a new particle's rotation
    const nn::util::Float3* m_pParticleScale = nullptr;                // and scale
    const nn::util::Float3* m_pParticleScaleRandomPercent = nullptr;   // the scale's part a random number takes off
    ParticleAttributeRef m_RotateAttribute{};
    ParticleAttributeRef m_ScaleAttribute{};
    const u8* m_pIsRenderingEnabled = nullptr;   // +0x1e8
    const u32* m_pMeshReady = nullptr;            // ParticleSettings/ParticleShapeType
    Primitive* m_pPrimitive = nullptr;
    const s32* m_pFollowType = nullptr;   // the particles' EmitterFollowType (other values: the identity matrix)
    const s32* m_pRepeatCount = nullptr;  // +0x208
    u8 m_HasRepeatCount = 0;
    u8 m_Reserved211[7] = {};
    const u32* m_pSortEnabled = nullptr;   // the particle sort kind (ParticleSortKind; 0: unsorted)

    friend struct RendererLayoutAssert;
};
static_assert(sizeof(ParticleRenderer) == 0x220);

void BindRenderState(nn::gfx::CommandBuffer* pCmd, const nn::gfx::BlendState* pBlend,
                     const nn::gfx::DepthStencilState* pDepth, const nn::gfx::RasterizerState* pRaster);

bool BindViewBlock(nn::gfx::CommandBuffer* pCmd, RenderInfo& info, const s8 slots[2], u64 alignment);

void BindSystemTextures(nn::gfx::CommandBuffer* pCmd, RenderInfo& info, const s8 aSlots[2], const s8 bSlots[2],
                        const s8 cSlots[2]);

void BindResourceTextures(nn::gfx::CommandBuffer* pCmd, const ResourceArray<TextureListEntry>& textures,
                          const SlotPair* pSlots);

/// All but the program, the mesh and what the modules and the callbacks bind. false: no room for the view's block
bool BindParticleState(const ParticleResource* pRes, s32 variationIndex, nn::gfx::CommandBuffer* pCmd, RenderInfo& info);

/// vfx_particle_renderer_draw

struct RendererLayoutAssert {
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pParticleRotate) == 0x1a0);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_ScaleAttribute) == 0x1d0);
    static_assert(NN_OFFSETOF(Renderer, m_DrawPass) == 0x10);
    static_assert(NN_OFFSETOF(Renderer, m_VariationBits) == 0x24);
    static_assert(NN_OFFSETOF(Renderer, m_FlagBits) == 0x28);
    static_assert(NN_OFFSETOF(Renderer, m_ppModules) == 0x30);
    static_assert(NN_OFFSETOF(Renderer, m_ModuleLists) == 0x50);
    static_assert(NN_OFFSETOF(Renderer, m_pResource) == 0x190);
    static_assert(NN_OFFSETOF(Renderer, m_IsInitialized) == 0x20);
    static_assert(NN_OFFSETOF(Renderer, m_ModuleCount) == 0x38);
    static_assert(NN_OFFSETOF(Renderer, m_ModuleEventMask) == 0x48);
    static_assert(NN_OFFSETOF(Renderer, m_pEmitter) == 0x188);
    static_assert(NN_OFFSETOF(Renderer, m_IsAllocatorGiven) == 0x198);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pIsRenderingEnabled) == 0x1e8);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pRepeatCount) == 0x208);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pMeshReady) == 0x1f0);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pPrimitive) == 0x1f8);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pFollowType) == 0x200);
    static_assert(NN_OFFSETOF(ParticleRenderer, m_pSortEnabled) == 0x218);
};

}  // namespace nn::vfx
