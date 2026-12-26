#pragma once
// A material's shading-model set (model_shader_set_init makes it, model_material_shader_setup keeps a list of them)

#include "engine/engine_Boundary.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/g3d/g3d_ResShaderProgram.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// ModelShaderBuffers::flags
enum class ModelShaderBuffersFlag : u8 {
    None = 0,
    Made = 1u << 0,                        // the buffers are made
};
NN_UTIL_ENUM_FLAGS(ModelShaderBuffersFlag)

/// How the set's shape is drawn as meshlets (ModelShaderSet::meshletProcess)
enum class MeshletProcess : u32 {
    None = 0,
    Passthrough = 1,
    NoOption = 2,   // meshlets, but the option gsys_meshlet_process_type is left at its default
    UsePrepass = 3,
};

/// The set's buffers (at +0x08 of the set; f_81545ae0 and f_8155f4d0 end such buffers too)
struct ModelShaderBuffers {
    const nn::g3d::ResShadingModelData* pShadingModel = nullptr;   // +0x00
    ModelShaderBuffersFlag flags = ModelShaderBuffersFlag::None;  // +0x08
    u8 reserved09[0x30 - 0x09] = {};
    void* pUnk30 = nullptr;                // +0x30
    void* pUnk38 = nullptr;                // +0x38
    nn::gfx::Buffer* pBuffers = nullptr;   // +0x40
    u8 reserved48[8] = {};
    u8 bufferCount = 0;                    // +0x50
    u8 reserved51[7] = {};

    /// Each buffer finalized, then the flags and +0x30, +0x38 cleared (gsys::ModelShaderBuffers::Finalize; the device is
    /// passed on to the buffers' finalize, which does not read it)
    GUEST_REPLACE() void Finalize(const void* pDevice);
};
static_assert(sizeof(ModelShaderBuffers) == 0x58);

/// One shading model's set of a material (0x238 bytes)
struct ModelShaderSet {
    const void* pVirtuals = nullptr;       // +0x000: engine::pModelShaderSetVirtuals
    ModelShaderBuffers buffers;            // +0x008
    u8 reserved060[0x88 - 0x60] = {};
    void* pUnk088 = nullptr;               // +0x088: with the buffers made, they are finalized at the end
    nn::g3d::ShaderSelector selector;      // +0x090
    void* pUnk0b8 = nullptr;               // +0x0b8
    u8 reserved0c0[8] = {};
    agl::GPUMemBlockBase memory;           // +0x0c8
    u8 unk108[0x228 - 0x108] = {};         // +0x108: made by f_80450a30; its destructor (f_8021d670) is empty
    u8 reserved228 = 0;
    u8 reserved229 = 0;
    u16 reserved22a = 0;
    MeshletProcess meshletProcess = MeshletProcess::None;   // +0x22c
    u8 index = 0;                          // +0x230: the vertex input it takes, among the shape's
    u8 reserved231[7] = {};

    /// The set's end: its buffers finalized when made and +0x88 is there, the memory of +0x88 and +0xb8 deleted, the
    /// memory block ended (gsys::ModelShaderSet::Destruct, slot 0 of its table; model_shader_set_delete then frees it)
    GUEST_REPLACE() void Destruct();
};
static_assert(NN_OFFSETOF(ModelShaderSet, pUnk088) == 0x88);
static_assert(NN_OFFSETOF(ModelShaderSet, selector) == 0x90);
static_assert(NN_OFFSETOF(ModelShaderSet, memory) == 0xc8);
static_assert(NN_OFFSETOF(ModelShaderSet, meshletProcess) == 0x22c);
static_assert(NN_OFFSETOF(ModelShaderSet, index) == 0x230);
static_assert(sizeof(ModelShaderSet) == 0x238);

}  // namespace gsys
