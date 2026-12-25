#pragma once

// A renderer's modules (the engine's draw modules): made by the renderer (Renderer::Init) from its resource's module
// resources, they add to its start, its calc and its draw. The vtable offsets in the comments are the engine's.
#include <string_view>

#include "nn/types.h"
#include "nn/vfx/vfx_ValueSource.h"

namespace nn::gfx {
class CommandBuffer;
class Shader;
}

namespace nn::vfx {

class Renderer;
class DrawModuleResource;
class Primitive;
class System;
class EmitterSet;
class Emitter;
class Resource;
struct InitContext;
struct ModuleDestroyInfo;
struct ComputeInfo;
struct RenderInfo;
struct RendererCalcInfo;
struct RendererPostCalcInfo;
struct RendererSecondStartInfo;
struct GpuWriteInfo;

/// What a module is made with (Renderer::Init builds it from its own)
struct DrawModuleCreateInfo {
    InitContext* pContext = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    u64 reserved18 = 0;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Renderer* pRenderer = nullptr;   // +0x30
    u64 userData = 0;
};
static_assert(sizeof(DrawModuleCreateInfo) == 0x40);

// The events of a module: their bits in its event mask (+0x08) and the renderer's (+0x48). The bits from 21 are
// those of the renderer's lists of modules (Renderer::ModuleListsRef: bit 21 + the list)
enum DrawModuleEvent : u32 {
    DrawModuleEvent_Start = 20,
    DrawModuleEvent_Calc = 21,
    DrawModuleEvent_PostCalc = 22,
    DrawModuleEvent_List2 = 23,
    DrawModuleEvent_GpuWrite = 24,
    DrawModuleEvent_List4 = 25,
    DrawModuleEvent_Prepare = 26,
    DrawModuleEvent_Check = 27,
    DrawModuleEvent_CheckCommand = 28,
    DrawModuleEvent_ProgramBind = 29,
    DrawModuleEvent_DrawSetup = 30,
    DrawModuleEvent_AfterDraw = 31,
    DrawModuleEvent_PrimitiveOverride = 32,
    DrawModuleEvent_InstanceCount = 33,
};
constexpr u32 DrawModuleListEvent = DrawModuleEvent_Calc;   // the bit of the first list

class DrawModule : public ValueSource {
public:
    // Its values: "<its class>/<name>" among its renderer's (f_812577e0 and the other finders)
    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;

    // f_81257480 (+0x290): its renderer and its resource
    virtual bool Init(DrawModuleResource* pResource, const DrawModuleCreateInfo& info) {
        m_Unk10 = 0;
        m_pRenderer = info.pRenderer;
        m_pResource = pResource;
        m_IsInitialized = 1;
        return true;
    }
    std::string_view GetName() const;   // f_812574d0: its resource's class
    // f_812574a0 (+0x298): no renderer and no resource
    void Finalize(const ModuleDestroyInfo&) {
        m_IsInitialized = 0;
        m_pRenderer = nullptr;
        m_pResource = nullptr;
        m_Unk10 = 0;
    }

    virtual bool OnStart(RendererSecondStartInfo&) { return true; }   // +0x310; false: the emitter ends
    virtual void OnCalc(f32 step, RendererCalcInfo&) {}                // +0x318
    virtual void OnPostCalc(f32 step, RendererPostCalcInfo&) {}        // +0x320
    virtual void OnGpuWrite(GpuWriteInfo&) {}                          // +0x330
    virtual void OnCompute(nn::gfx::CommandBuffer*, ComputeInfo&) {}   // +0x338: over the renderer's list 4
    // The draw events (the base's f_81257680, f_81257690, f_812576a0 ...; no module of the game has them)
    virtual void OnPrepare(Renderer*, RenderInfo&) {}                                        // +0x340
    virtual bool Check(Renderer*, RenderInfo&) { return false; }                             // +0x348
    virtual bool CheckCommand(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) { return true; }   // +0x350
    virtual void OnProgramBind(nn::gfx::CommandBuffer*, Renderer*, const nn::gfx::Shader*, RenderInfo&) {}   // +0x358
    virtual void OnDrawSetup(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}             // +0x360
    virtual void OnAfterDraw(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}             // +0x368
    virtual Primitive* FindPrimitive(RenderInfo&) { return nullptr; }       // +0x370: the mesh it makes
    virtual s32 ModifyInstanceCount(s32 count, RenderInfo&) { return count; }      // +0x378

    // Which events it has (+0x380 to +0x3e8, in DrawModuleEvent's order)
    virtual bool HasStartEvent() const { return false; }
    virtual bool HasCalcEvent() const { return false; }
    virtual bool HasPostCalcEvent() const { return false; }
    virtual bool HasList2Event() const { return false; }
    virtual bool HasGpuWriteEvent() const { return false; }
    virtual bool HasList4Event() const { return false; }
    virtual bool HasPrepareEvent() const { return false; }
    virtual bool HasCheckEvent() const { return false; }
    virtual bool HasCheckCommandEvent() const { return false; }
    virtual bool HasProgramBindEvent() const { return false; }
    virtual bool HasDrawSetupEvent() const { return false; }
    virtual bool HasAfterDrawEvent() const { return false; }
    virtual bool HasPrimitiveOverrideEvent() const { return false; }
    virtual bool HasInstanceCountEvent() const { return false; }

    /// Asks for each event whether it has it, and keeps the mask
    u64 CollectEvents();
    bool HasEvent(DrawModuleEvent event) const { return (m_EventMask >> event & 1) != 0; }

protected:
    ~DrawModule() = default;

    Renderer* GetRenderer() const { return m_pRenderer; }

private:
    u64 m_EventMask = 0;                          // +0x08
    u64 m_Unk10 = 0;
    Renderer* m_pRenderer = nullptr;              // +0x18
    DrawModuleResource* m_pResource = nullptr;    // +0x20
    u8 m_IsInitialized = 0;                       // +0x28
};
static_assert(sizeof(DrawModule) == 0x30);

/// The engine's DefaultDrawModule (vtable g_84cad6a8): draws its particles RepeatCount + 1 times
class DefaultDrawModule final : public DrawModule {
public:
    // f_812a92c0. false: no RepeatCount, the emitter ends
    bool OnStart(RendererSecondStartInfo&) override { return FindInt(&m_pRepeatCount, "RepeatCount") == FindResult::Found; }
    // f_812a9300
    s32 ModifyInstanceCount(s32 count, RenderInfo&) override {
        return m_pRepeatCount == nullptr ? count : (*m_pRepeatCount + 1) * count;
    }
    bool HasStartEvent() const override { return true; }           // f_812a9330
    bool HasInstanceCountEvent() const override { return true; }   // f_812a9340

private:
    const s32* m_pRepeatCount = nullptr;   // +0x30
};
static_assert(sizeof(DefaultDrawModule) == 0x38);

}  // namespace nn::vfx
