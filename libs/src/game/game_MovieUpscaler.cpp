#include "game/game_MovieUpscaler.h"

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace roulibr {

namespace {

// A kernel's passes as data: each function of the game is one straight run of NVN calls with these constants
enum class Op : u8 { Stage, Program, Storage, Texture, Image, Dispatch, Barrier };

struct Call {
    Op op;
    u8 slot;
    u32 a;   // the program's or the handle's index, the buffer range's offset, the group count in x
    u32 b;   // the buffer range's size, the group count in y
};

constexpr Call Stage() { return {Op::Stage, 0, 0, 0}; }
constexpr Call Program(u32 index) { return {Op::Program, 0, index, 0}; }
constexpr Call Storage(u8 slot, u32 offset, u32 size) { return {Op::Storage, slot, offset, size}; }
constexpr Call Texture(u8 slot, u32 handle) { return {Op::Texture, slot, handle, 0}; }
constexpr Call Image(u8 slot, u32 handle) { return {Op::Image, slot, handle, 0}; }
constexpr Call Dispatch(u32 x, u32 y) { return {Op::Dispatch, 0, x, y}; }
constexpr Call Barrier() { return {Op::Barrier, 0, 0, 0}; }

constexpr u32 kComputeStage = nn::gfx::ShaderStage_Compute;
constexpr u32 kComputeStageBits = 1u << kComputeStage;

struct Bindings {
    NvnCommandBufferObject* pCmd;
    const NvnProgramObject* const* ppPrograms;
    u64 bufferAddress;
    const u64* pTextureHandles;
    const u64* pImageHandles;
};

void Record(const Bindings& bindings, const Call& call) {
    nn::gfx::CommandBufferBackend& gpu = nn::gfx::GetDefaultCommandBackend();
    switch (call.op) {
    case Op::Stage: break;
    case Op::Program: gpu.BindProgram(bindings.pCmd, bindings.ppPrograms[call.a], kComputeStageBits); break;
    case Op::Storage: gpu.BindStorageBuffer(bindings.pCmd, kComputeStage, call.slot, bindings.bufferAddress + call.a, call.b); break;
    case Op::Texture: gpu.BindTexture(bindings.pCmd, kComputeStage, call.slot, bindings.pTextureHandles[call.a]); break;
    case Op::Image: gpu.BindImage(bindings.pCmd, kComputeStage, call.slot, bindings.pImageHandles[call.a]); break;
    case Op::Dispatch: gpu.DispatchCompute(bindings.pCmd, static_cast<s32>(call.a), static_cast<s32>(call.b), 1); break;
    case Op::Barrier: gpu.Barrier(bindings.pCmd, nn::gfx::BarrierBit_OrderPrimitives); break;
    }
}

// The passes a Stage() begins, as the game guards each: from firstStage on, while fewer than stageCount ran. (The calls
// are the game's as they stand under each guard: some kernels bind the next pass's program, or leave a pass's barrier
// to the next one.)
template <usize N>
void RecordStages(const Bindings& bindings, const Call (&calls)[N], u32 firstStage, u32 stageCount) {
    u32 stage = 0;
    u32 done = 0;
    bool running = false;
    for (const Call& call : calls) {
        if (call.op == Op::Stage) {
            if (running) done++;
            running = firstStage <= stage && done < stageCount;
            stage++;
        } else if (running) {
            Record(bindings, call);
        }
    }
}

template <usize N>
void RecordAll(const Bindings& bindings, const Call (&calls)[N]) {
    for (const Call& call : calls) Record(bindings, call);
}

// Rouleau540PX1_33
constexpr Call kRouleau540Px1_33[] = {
    Stage(), Program(8), Storage(0, 0x54700, 0xfd200), Texture(1, 0), Dispatch(1, 11520), Barrier(),
    Stage(), Program(6), Storage(0, 0x59a700, 0x384000), Storage(1, 0x54700, 0xfd200), Storage(2, 0x0, 0x1440), Storage(3, 0x1500, 0x40), Dispatch(3600, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54700, 0x384000), Storage(1, 0x59a700, 0x384000), Storage(2, 0x1600, 0x4800), Storage(3, 0x5e00, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x91e700, 0x384000), Storage(1, 0x54700, 0x384000), Storage(2, 0x5f00, 0x4800), Storage(3, 0xa700, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x54700, 0x1c2000), Storage(1, 0x91e700, 0x384000), Storage(2, 0xa800, 0x4000), Storage(3, 0xe800, 0x80), Dispatch(45, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x216700, 0x1c2000), Storage(1, 0x54700, 0x1c2000), Storage(2, 0xe900, 0x12000), Storage(3, 0x20900, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x54700, 0x1c2000), Storage(1, 0x216700, 0x1c2000), Storage(2, 0x20a00, 0x12000), Storage(3, 0x32a00, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x216700, 0x384000), Storage(1, 0x54700, 0x1c2000), Storage(2, 0x32b00, 0x4000), Storage(3, 0x36b00, 0x40), Storage(4, 0x91e700, 0x384000), Dispatch(82, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x91e700, 0x384000), Storage(1, 0x216700, 0x384000), Storage(2, 0x36c00, 0x4800), Storage(3, 0x3b400, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54700, 0x384000), Storage(1, 0x91e700, 0x384000), Storage(2, 0x3b500, 0x4800), Storage(3, 0x3fd00, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x91e700, 0x384000), Storage(1, 0x54700, 0x384000), Storage(2, 0x3fe00, 0x4800), Storage(3, 0x44600, 0x40), Storage(4, 0x59a700, 0x384000), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54700, 0x384000), Storage(1, 0x91e700, 0x384000), Storage(2, 0x44700, 0x4800), Storage(3, 0x48f00, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d8700, 0x384000), Storage(1, 0x54700, 0x384000), Storage(2, 0x49000, 0x4800), Storage(3, 0x4d800, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54700, 0x384000), Storage(1, 0x3d8700, 0x384000), Storage(2, 0x4d900, 0x4800), Storage(3, 0x52100, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3d8700, 0x1c2000), Storage(1, 0x54700, 0x384000), Storage(2, 0x52200, 0x2400), Storage(3, 0x54600, 0x20), Dispatch(140, 1), Barrier(),
    Stage(), Program(0), Image(0, 0), Storage(1, 0x3d8700, 0x1c2000), Dispatch(3600, 1), Barrier(),
};

// LinearRegressionBlurComponent<540, 960, 8, 4, 3, 16, 12>
constexpr Call kLinearRegressionBlur540x960_8[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(40, 30), Barrier(),
};

// Rouleau540PX1_5
constexpr Call kRouleau540Px1_5[] = {
    Stage(), Program(0), Storage(0, 0x78800, 0xff000), Texture(1, 0), Dispatch(1, 4080),
    Stage(), Barrier(), Program(8), Storage(0, 0x375800, 0x2fd000), Storage(1, 0x78800, 0xff000), Storage(2, 0x0, 0x3600), Storage(3, 0x3600, 0x60), Dispatch(105, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x78800, 0x2fd000), Storage(1, 0x375800, 0x2fd000), Storage(2, 0x3700, 0xa200), Storage(3, 0xd900, 0x60), Dispatch(60, 1),
    Stage(), Barrier(), Program(5), Storage(0, 0x672800, 0x2fd000), Storage(1, 0x78800, 0x2fd000), Storage(2, 0xda00, 0xa200), Storage(3, 0x17c00, 0x60), Dispatch(60, 1), Barrier(),
    Stage(), Program(6), Storage(0, 0x177800, 0xff000), Storage(1, 0x672800, 0x2fd000), Storage(2, 0x17d00, 0x6000), Storage(3, 0x1dd00, 0x80), Dispatch(1, 102),
    Stage(), Barrier(), Program(7), Storage(0, 0x78800, 0xff000), Storage(1, 0x177800, 0xff000), Storage(2, 0x1de00, 0x12000), Storage(3, 0x2fe00, 0x80), Dispatch(17, 15), Barrier(),
    Stage(), Program(7), Storage(0, 0x96f800, 0xff000), Storage(1, 0x78800, 0xff000), Storage(2, 0x2ff00, 0x12000), Storage(3, 0x41f00, 0x80), Dispatch(17, 15), Barrier(),
    Stage(), Program(9), Storage(0, 0x78800, 0x2fd000), Storage(1, 0x96f800, 0xff000), Storage(2, 0x42000, 0x6000), Storage(3, 0x48000, 0x60), Storage(4, 0x672800, 0x2fd000), Dispatch(1, 255), Barrier(),
    Stage(), Program(2), Storage(0, 0x672800, 0x2fd000), Storage(1, 0x78800, 0x2fd000), Storage(2, 0x48100, 0xa200), Storage(3, 0x52300, 0x60), Storage(4, 0x375800, 0x2fd000), Dispatch(45, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x375800, 0x2fd000), Storage(1, 0x672800, 0x2fd000), Storage(2, 0x52400, 0xa200), Storage(3, 0x5c600, 0x60), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x78800, 0x2fd000), Storage(1, 0x375800, 0x2fd000), Storage(2, 0x5c700, 0xa200), Storage(3, 0x66900, 0x60), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x375800, 0x2fd000), Storage(1, 0x78800, 0x2fd000), Storage(2, 0x66a00, 0xa200), Storage(3, 0x70c00, 0x60), Dispatch(60, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x78800, 0x2fd000), Storage(1, 0x375800, 0x2fd000), Storage(2, 0x70d00, 0x7980), Dispatch(1, 255), Barrier(),
    Stage(), Program(4), Storage(0, 0x4eb900, 0x23dc00), Storage(1, 0x78800, 0x2fd000), Storage(2, 0x78700, 0x48), Dispatch(256, 1), Barrier(),
    Stage(), Program(1), Image(0, 0), Storage(1, 0x4eb900, 0x23dc00), Dispatch(8160, 1), Barrier(),
};

// LinearRegressionBlurComponent<540, 960, 7, 3, 2, 16, 24>
constexpr Call kLinearRegressionBlur540x960_7[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(45, 17), Barrier(),
};

// RouleauYUVX2Component<540, 960, 2, 29, 47, 42, 91, 34, 37, 46>
constexpr Call kRouleauYuvX2_540x960[] = {
    Stage(), Program(6), Storage(0, 0x141ac00, 0x7e9000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x7e9000), Storage(1, 0x141ac00, 0x7e9000), Storage(2, 0x1300, 0x4800), Storage(3, 0x5b00, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0xc31c00, 0x7e9000), Storage(1, 0x54400, 0x7e9000), Storage(2, 0x5c00, 0x4800), Storage(3, 0xa400, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x54400, 0x3f4800), Storage(1, 0xc31c00, 0x7e9000), Storage(2, 0xa500, 0x4000), Storage(3, 0xe500, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x448c00, 0x3f4800), Storage(1, 0x54400, 0x3f4800), Storage(2, 0xe600, 0x12000), Storage(3, 0x20600, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x83d400, 0x3f4800), Storage(1, 0x448c00, 0x3f4800), Storage(2, 0x20700, 0x12000), Storage(3, 0x32700, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(0), Storage(0, 0x54400, 0x7e9000), Storage(1, 0x83d400, 0x3f4800), Storage(2, 0x32800, 0x4000), Storage(3, 0x36800, 0x40), Storage(4, 0xc31c00, 0x7e9000), Dispatch(70, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x83d400, 0x7e9000), Storage(1, 0x54400, 0x7e9000), Storage(2, 0x36900, 0x4800), Storage(3, 0x3b100, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x7e9000), Storage(1, 0x83d400, 0x7e9000), Storage(2, 0x3b200, 0x4800), Storage(3, 0x3fa00, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x83d400, 0x7e9000), Storage(1, 0x54400, 0x7e9000), Storage(2, 0x3fb00, 0x4800), Storage(3, 0x44300, 0x40), Storage(4, 0x141ac00, 0x7e9000), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x7e9000), Storage(1, 0x83d400, 0x7e9000), Storage(2, 0x44400, 0x4800), Storage(3, 0x48c00, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x83d400, 0x7e9000), Storage(1, 0x54400, 0x7e9000), Storage(2, 0x48d00, 0x4800), Storage(3, 0x4d500, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x7e9000), Storage(1, 0x83d400, 0x7e9000), Storage(2, 0x4d600, 0x4800), Storage(3, 0x51e00, 0x40), Dispatch(90, 1), Barrier(),
    Stage(), Program(2), Image(0, 0), Storage(1, 0x54400, 0x7e9000), Storage(2, 0x51f00, 0x2400), Storage(3, 0x54300, 0x20), Dispatch(210, 1), Barrier(),
};

// LinearRegressionBlurComponent<540, 960, 9, 2, 1, 16, 12>
constexpr Call kLinearRegressionBlur540x960_9[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(60, 45), Barrier(),
};

// Rouleau720PX1
constexpr Call kRouleau720Px1[] = {
    Stage(), Program(8), Storage(0, 0x3d9600, 0x1c2000), Texture(1, 0), Dispatch(1, 720), Barrier(),
    Stage(), Program(6), Storage(0, 0x55600, 0x384000), Storage(1, 0x3d9600, 0x1c2000), Storage(2, 0x0, 0x2400), Storage(3, 0x2400, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d9600, 0x384000), Storage(1, 0x55600, 0x384000), Storage(2, 0x2500, 0x4800), Storage(3, 0x6d00, 0x40), Dispatch(160, 1), Barrier(), Program(3),
    Stage(), Storage(0, 0x75d600, 0x384000), Storage(1, 0x3d9600, 0x384000), Storage(2, 0x6e00, 0x4800), Storage(3, 0xb600, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x3d9600, 0x1c2000), Storage(1, 0x75d600, 0x384000), Storage(2, 0xb700, 0x4000), Storage(3, 0xf700, 0x80), Dispatch(43, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x59b600, 0x1c2000), Storage(1, 0x3d9600, 0x1c2000), Storage(2, 0xf800, 0x12000), Storage(3, 0x21800, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0xae1600, 0x1c2000), Storage(1, 0x59b600, 0x1c2000), Storage(2, 0x21900, 0x12000), Storage(3, 0x33900, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x3d9600, 0x384000), Storage(1, 0xae1600, 0x1c2000), Storage(2, 0x33a00, 0x4000), Storage(3, 0x37a00, 0x40), Storage(4, 0x75d600, 0x384000), Dispatch(82, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x75d600, 0x384000), Storage(1, 0x3d9600, 0x384000), Storage(2, 0x37b00, 0x4800), Storage(3, 0x3c300, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d9600, 0x384000), Storage(1, 0x75d600, 0x384000), Storage(2, 0x3c400, 0x4800), Storage(3, 0x40c00, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x75d600, 0x384000), Storage(1, 0x3d9600, 0x384000), Storage(2, 0x40d00, 0x4800), Storage(3, 0x45500, 0x40), Storage(4, 0x55600, 0x384000), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x55600, 0x384000), Storage(1, 0x75d600, 0x384000), Storage(2, 0x45600, 0x4800), Storage(3, 0x49e00, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d9600, 0x384000), Storage(1, 0x55600, 0x384000), Storage(2, 0x49f00, 0x4800), Storage(3, 0x4e700, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x55600, 0x384000), Storage(1, 0x3d9600, 0x384000), Storage(2, 0x4e800, 0x4800), Storage(3, 0x53000, 0x40), Dispatch(160, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3d9600, 0x1c2000), Storage(1, 0x55600, 0x384000), Storage(2, 0x53100, 0x2400), Storage(3, 0x55500, 0x20), Dispatch(140, 1), Barrier(),
    Stage(), Program(0), Image(0, 0), Storage(1, 0x3d9600, 0x1c2000), Dispatch(3600, 1), Barrier(),
};

// LinearRegressionBlurComponent<720, 1280, 10, 1, 1, 16, 12>
constexpr Call kLinearRegressionBlur720x1280_10[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(40, 30), Barrier(),
};

// Rouleau720PX1_5
constexpr Call kRouleau720Px1_5[] = {
    Stage(), Program(9), Storage(0, 0x5be800, 0x1c2000), Texture(1, 0), Dispatch(1, 720), Barrier(),
    Stage(), Program(7), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x1c2000), Storage(2, 0x0, 0x3600), Storage(3, 0x3600, 0x60), Dispatch(160, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0xb04800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x3700, 0xa200), Storage(3, 0xd900, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x5be800, 0x546000), Storage(1, 0xb04800, 0x546000), Storage(2, 0xda00, 0xa200), Storage(3, 0x17c00, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0xb04800, 0x1c2000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x17d00, 0x6000), Storage(3, 0x1dd00, 0x80), Dispatch(3, 200), Barrier(),
    Stage(), Program(6), Storage(0, 0xcc6800, 0x1c2000), Storage(1, 0xb04800, 0x1c2000), Storage(2, 0x1de00, 0x12000), Storage(3, 0x2fe00, 0x80), Dispatch(30, 1),
    Stage(), Barrier(), Program(6), Storage(0, 0xb04800, 0x1c2000), Storage(1, 0xcc6800, 0x1c2000), Storage(2, 0x2ff00, 0x12000), Storage(3, 0x41f00, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(8), Storage(0, 0xcc6800, 0x546000), Storage(1, 0xb04800, 0x1c2000), Storage(2, 0x42000, 0x6000), Storage(3, 0x48000, 0x60), Storage(4, 0x5be800, 0x546000), Dispatch(48, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x5be800, 0x546000), Storage(1, 0xcc6800, 0x546000), Storage(2, 0x48100, 0xa200), Storage(3, 0x52300, 0x60), Storage(4, 0x78800, 0x546000), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x52400, 0xa200), Storage(3, 0x5c600, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x5be800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x5c700, 0xa200), Storage(3, 0x66900, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x66a00, 0xa200), Storage(3, 0x70c00, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x5be800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x70d00, 0x7980), Dispatch(12, 100), Barrier(),
    Stage(), Program(3), Storage(0, 0x78800, 0x3f4800), Storage(1, 0x5be800, 0x546000), Storage(2, 0x78700, 0x48), Dispatch(256, 1), Barrier(),
    Stage(), Program(0), Image(0, 0), Storage(1, 0x78800, 0x3f4800), Dispatch(5760, 1), Barrier(),
};

// LinearRegressionBlurComponent<720, 1280, 11, 3, 2, 16, 12>
constexpr Call kLinearRegressionBlur720x1280_11[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(60, 45), Barrier(),
};

// RouleauYUVX1Component<1080, 1920, 5, 47, 42, 35, 34, 37, 25, 29>
constexpr Call kRouleauYuvX1_1080x1920[] = {
    Stage(), Program(6), Storage(0, 0x55600, 0x7e9000), Texture(1, 0), Storage(2, 0x0, 0x2400), Storage(3, 0x2400, 0x40), Dispatch(330, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x83e600, 0x7e9000), Storage(1, 0x55600, 0x7e9000), Storage(2, 0x2500, 0x4800), Storage(3, 0x6d00, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x1027600, 0x7e9000), Storage(1, 0x83e600, 0x7e9000), Storage(2, 0x6e00, 0x4800), Storage(3, 0xb600, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x83e600, 0x3f4800), Storage(1, 0x1027600, 0x7e9000), Storage(2, 0xb700, 0x4000), Storage(3, 0xf700, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0xc32e00, 0x3f4800), Storage(1, 0x83e600, 0x3f4800), Storage(2, 0xf800, 0x12000), Storage(3, 0x21800, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x1810600, 0x3f4800), Storage(1, 0xc32e00, 0x3f4800), Storage(2, 0x21900, 0x12000), Storage(3, 0x33900, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x83e600, 0x7e9000), Storage(1, 0x1810600, 0x3f4800), Storage(2, 0x33a00, 0x4000), Storage(3, 0x37a00, 0x40), Storage(4, 0x1027600, 0x7e9000), Dispatch(70, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x1027600, 0x7e9000), Storage(1, 0x83e600, 0x7e9000), Storage(2, 0x37b00, 0x4800), Storage(3, 0x3c300, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x83e600, 0x7e9000), Storage(1, 0x1027600, 0x7e9000), Storage(2, 0x3c400, 0x4800), Storage(3, 0x40c00, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x1027600, 0x7e9000), Storage(1, 0x83e600, 0x7e9000), Storage(2, 0x40d00, 0x4800), Storage(3, 0x45500, 0x40), Storage(4, 0x55600, 0x7e9000), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x55600, 0x7e9000), Storage(1, 0x1027600, 0x7e9000), Storage(2, 0x45600, 0x4800), Storage(3, 0x49e00, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x1027600, 0x7e9000), Storage(1, 0x55600, 0x7e9000), Storage(2, 0x49f00, 0x4800), Storage(3, 0x4e700, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x83e600, 0x7e9000), Storage(1, 0x1027600, 0x7e9000), Storage(2, 0x4e800, 0x4800), Storage(3, 0x53000, 0x40), Dispatch(240, 1), Barrier(),
    Stage(), Program(2), Image(0, 0), Storage(1, 0x83e600, 0x7e9000), Storage(2, 0x53100, 0x2400), Storage(3, 0x55500, 0x20), Dispatch(210, 1), Barrier(),
};

// LinearRegressionBlurComponent<1080, 1920, 12, 1, 1, 16, 12>
constexpr Call kLinearRegressionBlur1080x1920_12[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(60, 45), Barrier(),
};

// RouleauRGBX1Component<1080, 1920, 6, 36, 46, 84, 88, 29, 38, 24, 1, 6>
constexpr Call kRouleauRgbX1_1080x1920[] = {
    Stage(), Program(0), Storage(0, 0x3c320, 0xfd2000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x20), Dispatch(900, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x17f7320, 0xfd2000), Storage(1, 0x3c320, 0xfd2000), Storage(2, 0x1300, 0x1200), Storage(3, 0x2500, 0x20), Dispatch(720, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3c320, 0x7e9000), Storage(1, 0x17f7320, 0xfd2000), Storage(2, 0x2600, 0x1000), Storage(3, 0x3600, 0x40), Dispatch(97, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x825320, 0x7e9000), Storage(1, 0x3c320, 0x7e9000), Storage(2, 0x3700, 0x4800), Storage(3, 0x7f00, 0x40), Dispatch(120, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x3c320, 0x3f4800), Storage(1, 0x825320, 0x7e9000), Storage(2, 0x8000, 0x4000), Storage(3, 0xc000, 0x80), Dispatch(70, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x430b20, 0x3f4800), Storage(1, 0x3c320, 0x3f4800), Storage(2, 0xc100, 0x12000), Storage(3, 0x1e100, 0x80), Dispatch(60, 1),
    Stage(), Barrier(), Program(5), Storage(0, 0x3c320, 0x3f4800), Storage(1, 0x430b20, 0x3f4800), Storage(2, 0x1e200, 0x12000), Storage(3, 0x30200, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(6), Storage(0, 0x100e320, 0x7e9000), Storage(1, 0x3c320, 0x3f4800), Storage(2, 0x30300, 0x4000), Storage(3, 0x34300, 0x40), Storage(4, 0x825320, 0x7e9000), Dispatch(85, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3c320, 0x7e9000), Storage(1, 0x100e320, 0x7e9000), Storage(2, 0x34400, 0x4800), Storage(3, 0x38c00, 0x40), Dispatch(120, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x825320, 0xfd2000), Storage(1, 0x3c320, 0x7e9000), Storage(2, 0x38d00, 0x4000), Storage(3, 0x39d00, 0x40), Storage(4, 0x17f7320, 0xfd2000), Dispatch(8100, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x17f7320, 0xfd2000), Storage(1, 0x825320, 0xfd2000), Storage(2, 0x39e00, 0x1200), Storage(3, 0x3b000, 0x20), Dispatch(720, 1), Barrier(),
    Stage(), Program(8), Image(0, 0), Storage(1, 0x17f7320, 0xfd2000), Storage(2, 0x3b100, 0x1200), Storage(3, 0x3c300, 0x20), Texture(4, 0), Dispatch(5400, 1), Barrier(),
};

// Rouleau720PX1_5_Residual
constexpr Call kRouleau720Px1_5_Residual[] = {
    Stage(), Program(9), Storage(0, 0x5be800, 0x1c2000), Texture(1, 0), Dispatch(1, 720), Barrier(),
    Stage(), Program(7), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x1c2000), Storage(2, 0x0, 0x3600), Storage(3, 0x3600, 0x60), Dispatch(160, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0xb04800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x3700, 0xa200), Storage(3, 0xd900, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x5be800, 0x546000), Storage(1, 0xb04800, 0x546000), Storage(2, 0xda00, 0xa200), Storage(3, 0x17c00, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0xb04800, 0x1c2000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x17d00, 0x6000), Storage(3, 0x1dd00, 0x80), Dispatch(3, 200), Barrier(),
    Stage(), Program(6), Storage(0, 0xcc6800, 0x1c2000), Storage(1, 0xb04800, 0x1c2000), Storage(2, 0x1de00, 0x12000), Storage(3, 0x2fe00, 0x80), Dispatch(30, 1),
    Stage(), Barrier(), Program(6), Storage(0, 0xb04800, 0x1c2000), Storage(1, 0xcc6800, 0x1c2000), Storage(2, 0x2ff00, 0x12000), Storage(3, 0x41f00, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(8), Storage(0, 0xcc6800, 0x546000), Storage(1, 0xb04800, 0x1c2000), Storage(2, 0x42000, 0x6000), Storage(3, 0x48000, 0x60), Storage(4, 0x5be800, 0x546000), Dispatch(48, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x5be800, 0x546000), Storage(1, 0xcc6800, 0x546000), Storage(2, 0x48100, 0xa200), Storage(3, 0x52300, 0x60), Storage(4, 0x78800, 0x546000), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x52400, 0xa200), Storage(3, 0x5c600, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x5be800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x5c700, 0xa200), Storage(3, 0x66900, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x78800, 0x546000), Storage(1, 0x5be800, 0x546000), Storage(2, 0x66a00, 0xa200), Storage(3, 0x70c00, 0x60), Dispatch(140, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x5be800, 0x546000), Storage(1, 0x78800, 0x546000), Storage(2, 0x70d00, 0x7980), Dispatch(12, 100), Barrier(),
    Stage(), Program(3), Storage(0, 0x78800, 0x3f4800), Storage(1, 0x5be800, 0x546000), Storage(2, 0x78700, 0x48), Dispatch(256, 1), Barrier(),
    Stage(), Program(0), Image(0, 0), Storage(1, 0x78800, 0x3f4800), Texture(2, 0), Dispatch(5760, 1), Barrier(),
};

// RouleauYUVX2Component<432, 768, 26, 16, 56, 26, 54, 17, 42, 34>
constexpr Call kRouleauYuvX2_432x768[] = {
    Stage(), Program(6), Storage(0, 0xcfc400, 0x510000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x40), Dispatch(168, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x510000), Storage(1, 0xcfc400, 0x510000), Storage(2, 0x1300, 0x4800), Storage(3, 0x5b00, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x7ec400, 0x510000), Storage(1, 0x54400, 0x510000), Storage(2, 0x5c00, 0x4800), Storage(3, 0xa400, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x54400, 0x288000), Storage(1, 0x7ec400, 0x510000), Storage(2, 0xa500, 0x4000), Storage(3, 0xe500, 0x80), Dispatch(77, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x2dc400, 0x288000), Storage(1, 0x54400, 0x288000), Storage(2, 0xe600, 0x12000), Storage(3, 0x20600, 0x80), Dispatch(36, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x564400, 0x288000), Storage(1, 0x2dc400, 0x288000), Storage(2, 0x20700, 0x12000), Storage(3, 0x32700, 0x80), Dispatch(36, 1), Barrier(),
    Stage(), Program(0), Storage(0, 0x54400, 0x510000), Storage(1, 0x564400, 0x288000), Storage(2, 0x32800, 0x4000), Storage(3, 0x36800, 0x40), Storage(4, 0x7ec400, 0x510000), Dispatch(81, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x564400, 0x510000), Storage(1, 0x54400, 0x510000), Storage(2, 0x36900, 0x4800), Storage(3, 0x3b100, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x510000), Storage(1, 0x564400, 0x510000), Storage(2, 0x3b200, 0x4800), Storage(3, 0x3fa00, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x564400, 0x510000), Storage(1, 0x54400, 0x510000), Storage(2, 0x3fb00, 0x4800), Storage(3, 0x44300, 0x40), Storage(4, 0xcfc400, 0x510000), Dispatch(96, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x510000), Storage(1, 0x564400, 0x510000), Storage(2, 0x44400, 0x4800), Storage(3, 0x48c00, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x564400, 0x510000), Storage(1, 0x54400, 0x510000), Storage(2, 0x48d00, 0x4800), Storage(3, 0x4d500, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x510000), Storage(1, 0x564400, 0x510000), Storage(2, 0x4d600, 0x4800), Storage(3, 0x51e00, 0x40), Dispatch(96, 1), Barrier(),
    Stage(), Program(2), Image(0, 0), Storage(1, 0x54400, 0x510000), Storage(2, 0x51f00, 0x2400), Storage(3, 0x54300, 0x20), Dispatch(216, 1), Barrier(),
};

// LinearRegressionBlurComponent<432, 768, 31, 2, 1, 16, 12>
constexpr Call kLinearRegressionBlur432x768_31[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(48, 36), Barrier(),
};

// RouleauYUVX2Component<360, 640, 32, 11, 15, 26, 20, 17, 34, 22>
constexpr Call kRouleauYuvX2_360x640[] = {
    Stage(), Program(6), Storage(0, 0x91e400, 0x384000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x384000), Storage(1, 0x91e400, 0x384000), Storage(2, 0x1300, 0x4800), Storage(3, 0x5b00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x59a400, 0x384000), Storage(1, 0x54400, 0x384000), Storage(2, 0x5c00, 0x4800), Storage(3, 0xa400, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x54400, 0x1c2000), Storage(1, 0x59a400, 0x384000), Storage(2, 0xa500, 0x4000), Storage(3, 0xe500, 0x80), Dispatch(53, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x216400, 0x1c2000), Storage(1, 0x54400, 0x1c2000), Storage(2, 0xe600, 0x12000), Storage(3, 0x20600, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x3d8400, 0x1c2000), Storage(1, 0x216400, 0x1c2000), Storage(2, 0x20700, 0x12000), Storage(3, 0x32700, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(0), Storage(0, 0x54400, 0x384000), Storage(1, 0x3d8400, 0x1c2000), Storage(2, 0x32800, 0x4000), Storage(3, 0x36800, 0x40), Storage(4, 0x59a400, 0x384000), Dispatch(82, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d8400, 0x384000), Storage(1, 0x54400, 0x384000), Storage(2, 0x36900, 0x4800), Storage(3, 0x3b100, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x384000), Storage(1, 0x3d8400, 0x384000), Storage(2, 0x3b200, 0x4800), Storage(3, 0x3fa00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x3d8400, 0x384000), Storage(1, 0x54400, 0x384000), Storage(2, 0x3fb00, 0x4800), Storage(3, 0x44300, 0x40), Storage(4, 0x91e400, 0x384000), Dispatch(240, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x384000), Storage(1, 0x3d8400, 0x384000), Storage(2, 0x44400, 0x4800), Storage(3, 0x48c00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3d8400, 0x384000), Storage(1, 0x54400, 0x384000), Storage(2, 0x48d00, 0x4800), Storage(3, 0x4d500, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x54400, 0x384000), Storage(1, 0x3d8400, 0x384000), Storage(2, 0x4d600, 0x4800), Storage(3, 0x51e00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(2), Image(0, 0), Storage(1, 0x54400, 0x384000), Storage(2, 0x51f00, 0x2400), Storage(3, 0x54300, 0x20), Dispatch(140, 1), Barrier(),
};

// LinearRegressionBlurComponent<360, 640, 35, 2, 1, 32, 12>
constexpr Call kLinearRegressionBlur360x640_35[] = {
    Program(0), Image(0, 0), Texture(1, 0), Texture(2, 1), Texture(3, 2), Dispatch(20, 30), Barrier(),
};

// RouleauRGBX1Component<720, 1280, 36, 29, 39, 11, 20, 13, 36, 11, 1, 4>
constexpr Call kRouleauRgbX1_720x1280[] = {
    Stage(), Program(0), Storage(0, 0x3c320, 0x708000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x20), Dispatch(520, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0xac8320, 0x708000), Storage(1, 0x3c320, 0x708000), Storage(2, 0x1300, 0x1200), Storage(3, 0x2500, 0x20), Dispatch(400, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3c320, 0x384000), Storage(1, 0xac8320, 0x708000), Storage(2, 0x2600, 0x1000), Storage(3, 0x3600, 0x40), Dispatch(328, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3c0320, 0x384000), Storage(1, 0x3c320, 0x384000), Storage(2, 0x3700, 0x4800), Storage(3, 0x7f00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x3c320, 0x1c2000), Storage(1, 0x3c0320, 0x384000), Storage(2, 0x8000, 0x4000), Storage(3, 0xc000, 0x80), Dispatch(70, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x1fe320, 0x1c2000), Storage(1, 0x3c320, 0x1c2000), Storage(2, 0xc100, 0x12000), Storage(3, 0x1e100, 0x80), Dispatch(30, 1),
    Stage(), Barrier(), Program(5), Storage(0, 0x3c320, 0x1c2000), Storage(1, 0x1fe320, 0x1c2000), Storage(2, 0x1e200, 0x12000), Storage(3, 0x30200, 0x80), Dispatch(30, 1), Barrier(),
    Stage(), Program(6), Storage(0, 0x744320, 0x384000), Storage(1, 0x3c320, 0x1c2000), Storage(2, 0x30300, 0x4000), Storage(3, 0x34300, 0x40), Storage(4, 0x3c0320, 0x384000), Dispatch(82, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3c320, 0x384000), Storage(1, 0x744320, 0x384000), Storage(2, 0x34400, 0x4800), Storage(3, 0x38c00, 0x40), Dispatch(180, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x3c0320, 0x708000), Storage(1, 0x3c320, 0x384000), Storage(2, 0x38d00, 0x4000), Storage(3, 0x39d00, 0x40), Storage(4, 0xac8320, 0x708000), Dispatch(3600, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0xac8320, 0x708000), Storage(1, 0x3c0320, 0x708000), Storage(2, 0x39e00, 0x1200), Storage(3, 0x3b000, 0x20), Dispatch(400, 1), Barrier(),
    Stage(), Program(8), Image(0, 0), Storage(1, 0xac8320, 0x708000), Storage(2, 0x3b100, 0x1200), Storage(3, 0x3c300, 0x20), Texture(4, 0), Dispatch(3600, 1), Barrier(),
};

// RouleauRGBX1Component<608, 512, 37, 25, 27, 12, 15, 8, 13, 4, 1, 4>
constexpr Call kRouleauRgbX1_608x512[] = {
    Stage(), Program(0), Storage(0, 0x3c320, 0x260000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x20), Dispatch(208, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x3cc320, 0x260000), Storage(1, 0x3c320, 0x260000), Storage(2, 0x1300, 0x1200), Storage(3, 0x2500, 0x20), Dispatch(192, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3c320, 0x130000), Storage(1, 0x3cc320, 0x260000), Storage(2, 0x2600, 0x1000), Storage(3, 0x3600, 0x40), Dispatch(102, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x16c320, 0x130000), Storage(1, 0x3c320, 0x130000), Storage(2, 0x3700, 0x4800), Storage(3, 0x7f00, 0x40), Dispatch(88, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x3c320, 0x98000), Storage(1, 0x16c320, 0x130000), Storage(2, 0x8000, 0x4000), Storage(3, 0xc000, 0x80), Dispatch(38, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0xd4320, 0x98000), Storage(1, 0x3c320, 0x98000), Storage(2, 0xc100, 0x12000), Storage(3, 0x1e100, 0x80), Dispatch(24, 1),
    Stage(), Barrier(), Program(5), Storage(0, 0x3c320, 0x98000), Storage(1, 0xd4320, 0x98000), Storage(2, 0x1e200, 0x12000), Storage(3, 0x30200, 0x80), Dispatch(24, 1), Barrier(),
    Stage(), Program(6), Storage(0, 0x29c320, 0x130000), Storage(1, 0x3c320, 0x98000), Storage(2, 0x30300, 0x4000), Storage(3, 0x34300, 0x40), Storage(4, 0x16c320, 0x130000), Dispatch(76, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3c320, 0x130000), Storage(1, 0x29c320, 0x130000), Storage(2, 0x34400, 0x4800), Storage(3, 0x38c00, 0x40), Dispatch(88, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0x16c320, 0x260000), Storage(1, 0x3c320, 0x130000), Storage(2, 0x38d00, 0x4000), Storage(3, 0x39d00, 0x40), Storage(4, 0x3cc320, 0x260000), Dispatch(1216, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x3cc320, 0x260000), Storage(1, 0x16c320, 0x260000), Storage(2, 0x39e00, 0x1200), Storage(3, 0x3b000, 0x20), Dispatch(192, 1), Barrier(),
    Stage(), Program(8), Image(0, 0), Storage(1, 0x3cc320, 0x260000), Storage(2, 0x3b100, 0x1200), Storage(3, 0x3c300, 0x20), Texture(4, 0), Dispatch(1216, 1), Barrier(),
};

// RouleauRGBX1Component<1440, 2560, 44, 60, 62, 93, 55, 60, 54, 42, 1, 60>
constexpr Call kRouleauRgbX1_1440x2560[] = {
    Stage(), Program(0), Storage(0, 0x3c320, 0x1c20000), Texture(1, 0), Storage(2, 0x0, 0x1200), Storage(3, 0x1200, 0x20), Dispatch(960, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x2a6c320, 0x1c20000), Storage(1, 0x3c320, 0x1c20000), Storage(2, 0x1300, 0x1200), Storage(3, 0x2500, 0x20), Dispatch(960, 1), Barrier(),
    Stage(), Program(2), Storage(0, 0x3c320, 0xe10000), Storage(1, 0x2a6c320, 0x1c20000), Storage(2, 0x2600, 0x1000), Storage(3, 0x3600, 0x40), Dispatch(155, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0xe4c320, 0xe10000), Storage(1, 0x3c320, 0xe10000), Storage(2, 0x3700, 0x4800), Storage(3, 0x7f00, 0x40), Dispatch(280, 1), Barrier(),
    Stage(), Program(4), Storage(0, 0x3c320, 0x708000), Storage(1, 0xe4c320, 0xe10000), Storage(2, 0x8000, 0x4000), Storage(3, 0xc000, 0x80), Dispatch(60, 1), Barrier(),
    Stage(), Program(5), Storage(0, 0x744320, 0x708000), Storage(1, 0x3c320, 0x708000), Storage(2, 0xc100, 0x12000), Storage(3, 0x1e100, 0x80), Dispatch(80, 1),
    Stage(), Barrier(), Program(5), Storage(0, 0x3c320, 0x708000), Storage(1, 0x744320, 0x708000), Storage(2, 0x1e200, 0x12000), Storage(3, 0x30200, 0x80), Dispatch(80, 1), Barrier(),
    Stage(), Program(6), Storage(0, 0x1c5c320, 0xe10000), Storage(1, 0x3c320, 0x708000), Storage(2, 0x30300, 0x4000), Storage(3, 0x34300, 0x40), Storage(4, 0xe4c320, 0xe10000), Dispatch(86, 1), Barrier(),
    Stage(), Program(3), Storage(0, 0x3c320, 0xe10000), Storage(1, 0x1c5c320, 0xe10000), Storage(2, 0x34400, 0x4800), Storage(3, 0x38c00, 0x40), Dispatch(280, 1), Barrier(),
    Stage(), Program(7), Storage(0, 0xe4c320, 0x1c20000), Storage(1, 0x3c320, 0xe10000), Storage(2, 0x38d00, 0x4000), Storage(3, 0x39d00, 0x40), Storage(4, 0x2a6c320, 0x1c20000), Dispatch(14400, 1), Barrier(),
    Stage(), Program(1), Storage(0, 0x2a6c320, 0x1c20000), Storage(1, 0xe4c320, 0x1c20000), Storage(2, 0x39e00, 0x1200), Storage(3, 0x3b000, 0x20), Dispatch(960, 1), Barrier(),
    Stage(), Program(8), Image(0, 0), Storage(1, 0x2a6c320, 0x1c20000), Storage(2, 0x3b100, 0x1200), Storage(3, 0x3c300, 0x20), Texture(4, 0), Dispatch(960, 1), Barrier(),
};

}  // namespace

void DispatchRouleau540Px1_33(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleau540Px1_33, firstStage, stageCount);
}

void DispatchLinearRegressionBlur540x960_8(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur540x960_8);
}

void DispatchRouleau540Px1_5(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleau540Px1_5, firstStage, stageCount);
}

void DispatchLinearRegressionBlur540x960_7(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur540x960_7);
}

void DispatchRouleauYuvX2_540x960(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauYuvX2_540x960, firstStage, stageCount);
}

void DispatchLinearRegressionBlur540x960_9(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur540x960_9);
}

void DispatchRouleau720Px1(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleau720Px1, firstStage, stageCount);
}

void DispatchLinearRegressionBlur720x1280_10(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur720x1280_10);
}

void DispatchRouleau720Px1_5(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleau720Px1_5, firstStage, stageCount);
}

void DispatchLinearRegressionBlur720x1280_11(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur720x1280_11);
}

void DispatchRouleauYuvX1_1080x1920(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauYuvX1_1080x1920, firstStage, stageCount);
}

void DispatchLinearRegressionBlur1080x1920_12(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur1080x1920_12);
}

void DispatchRouleauRgbX1_1080x1920(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauRgbX1_1080x1920, firstStage, stageCount);
}

void DispatchRouleau720Px1_5_Residual(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleau720Px1_5_Residual, firstStage, stageCount);
}

void DispatchRouleauYuvX2_432x768(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauYuvX2_432x768, firstStage, stageCount);
}

void DispatchLinearRegressionBlur432x768_31(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur432x768_31);
}

void DispatchRouleauYuvX2_360x640(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauYuvX2_360x640, firstStage, stageCount);
}

void DispatchLinearRegressionBlur360x640_35(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles) {
    RecordAll({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kLinearRegressionBlur360x640_35);
}

void DispatchRouleauRgbX1_720x1280(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauRgbX1_720x1280, firstStage, stageCount);
}

void DispatchRouleauRgbX1_608x512(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauRgbX1_608x512, firstStage, stageCount);
}

void DispatchRouleauRgbX1_1440x2560(const RouleauComputeComponent*, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms, u64 bufferAddress,
        const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount) {
    RecordStages({pCmd, ppPrograms, bufferAddress, pTextureHandles, pImageHandles}, kRouleauRgbX1_1440x2560, firstStage, stageCount);
}

}  // namespace roulibr
