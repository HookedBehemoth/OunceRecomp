// Tests of the shared foundations: formats and NVN enums, Float16, hashes, matrix and vector helpers, sead strings,
// cameras and the nn::gfx memory pool type.
#include <cstring>
#include <new>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_ParameterIO.h"
#include "agl/agl_RenderTarget.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/mem/mem_NumberLineAllocator.h"
#include "nn/util/util_BytePtr.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"
#include "nvn/nvn_Enum.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Hash.h"
#include "sead/sead_SafeString.h"
#include "test_harness.h"

namespace {

enum class TestFlag : u8 {
    A = 1u << 0,
    B = 1u << 1,
    High = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(TestFlag)

void TestEnumFlags() {
    using nn::util::HasAll;
    using nn::util::HasAny;
    static_assert(sizeof(TestFlag) == 1);
    static_assert(nn::util::ToUnderlying(TestFlag::A | TestFlag::High) == 0x81);
    static_assert(HasAny(TestFlag::A | TestFlag::B, TestFlag::B));
    TestFlag flags{};
    NN_TEST_CHECK(nn::util::IsNone(flags));
    flags |= TestFlag::A;
    flags |= TestFlag::High;
    NN_TEST_CHECK(HasAny(flags, TestFlag::A));
    NN_TEST_CHECK(!HasAny(flags, TestFlag::B));
    NN_TEST_CHECK(HasAny(flags, TestFlag::A | TestFlag::B));
    NN_TEST_CHECK(!HasAll(flags, TestFlag::A | TestFlag::B));
    NN_TEST_CHECK(HasAll(flags, TestFlag::A | TestFlag::High));
    flags &= ~TestFlag::A;
    NN_TEST_CHECK(nn::util::ToUnderlying(flags) == 0x80);   // (~ stays within the u8)
    flags ^= TestFlag::High | TestFlag::B;
    NN_TEST_CHECK(flags == TestFlag::B);
    NN_TEST_CHECK((flags & TestFlag::High) == TestFlag{});
}

void TestFormats() {
    using namespace nn::gfx;
    NN_TEST_CHECK(AttributeFormat_8_Unorm == 0x201u);
    NN_TEST_CHECK(AttributeFormat_16_Float == 0xa05u);
    NN_TEST_CHECK(AttributeFormat_16_16_Snorm == 0x1202u);
    NN_TEST_CHECK(AttributeFormat_32_Float == 0x1405u);
    NN_TEST_CHECK(AttributeFormat_32_32_32_32_Float == 0x1905u);
    NN_TEST_CHECK(AttributeFormat_10_10_10_2_Snorm == 0xe02u);
    NN_TEST_CHECK(GetChannelFormat(AttributeFormat_16_16_16_16_Float) == ChannelFormat_R16_G16_B16_A16);
    NN_TEST_CHECK(GetTypeFormat(AttributeFormat_8_8_8_8_Snorm) == TypeFormat_Snorm);
    NN_TEST_CHECK(ImageFormat_R8_G8_B8_A8_Unorm == 0xb01u);
    NN_TEST_CHECK(ImageFormat_D32_Float == 0x1407u);
    NN_TEST_CHECK(sizeof(BufferInfoData) == 0x10 && sizeof(VertexBufferStateInfoData) == 0x10);
}

void TestNvnEnums() {
    // (the fixed state's: the engine's contexts and tables hold these numbers)
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::Zero) == 1u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::SrcAlpha) == 5u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::OneMinusSrcAlpha) == 6u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::DstColor) == 9u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::ConstantColor) == 0x61u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::BlendFunc::OneMinusConstantAlpha) == 0x64u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::CompareFunc::Never) == 1u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::CompareFunc::Always) == 8u);
    NN_TEST_CHECK(static_cast<u32>(nn::gfx::Face::FrontAndBack) == 3u);
    NN_TEST_CHECK(nn::gfx::BarrierBit_OrderFragments == 0x2u);
    NN_TEST_CHECK(nn::gfx::BarrierBit_InvalidateTexture == 0x10u);
    NN_TEST_CHECK(nn::gfx::BarrierBit_InvalidateL2Cache == 0x100u);
    NN_TEST_CHECK(static_cast<u32>(nvn::TextureTarget::Target1dArray) == 3u);
    NN_TEST_CHECK(nn::util::ToUnderlying(nn::gfx::NvnMemoryPoolFlags::CpuCached) == 4u);
    // nn::gfx's stages to a program's
    NN_TEST_CHECK(nn::gfx::ToProgramStage(nn::gfx::ShaderStage_Pixel) == nn::gfx::ProgramStage::Fragment);
    NN_TEST_CHECK(nn::gfx::ToProgramStage(nn::gfx::ShaderStage_Hull) == nn::gfx::ProgramStage::TessControl);
}

void TestFloat16() {
    using nn::util::Float16;
    NN_TEST_CHECK(Float16(1.0f).GetBits() == 0x3c00u);
    NN_TEST_CHECK(Float16(-2.0f).GetBits() == 0xc000u);
    NN_TEST_CHECK(Float16(65504.0f).GetBits() == 0x7bffu);
    NN_TEST_CHECK(Float16(1e6f).GetBits() == 0x7c00u);          // overflow: infinity
    NN_TEST_CHECK(Float16(5.96046448e-8f).GetBits() == 0x0001u);  // the smallest denormal
    NN_TEST_CHECK(nn::util::ConvertFloat16ToFloat32(0x3555u) > 0.333f);
    NN_TEST_CHECK(nn::util::ConvertFloat16ToFloat32(0x0001u) == 5.96046448e-8f);
    // round to nearest even: 1 + 2^-11 lies halfway between 1 and the next half
    NN_TEST_CHECK(nn::util::ConvertFloat32ToFloat16(1.0f + 0x1p-11f) == 0x3c00u);
    NN_TEST_CHECK(nn::util::ConvertFloat32ToFloat16(1.0f + 0x1p-11f + 0x1p-20f) == 0x3c01u);
    const f32 nan = nn::util::ConvertFloat16ToFloat32(0x7e00u);
    NN_TEST_CHECK(nan != nan);
}

void TestHashes() {
    // zlib crc32("123456789") = 0xcbf43926, crc32c = 0xe3069283
    NN_TEST_CHECK(nn::util::CalculateCrc32("123456789") == 0xcbf43926u);
    NN_TEST_CHECK(sead::HashCRC32::calcStringHash("123456789") == 0xcbf43926u);
    NN_TEST_CHECK(sead::HashCRC32::calcHash("123456789", 9) == 0xcbf43926u);
    NN_TEST_CHECK(sead::HashCRC32::calcStringHash("") == 0u);
    u32 crc = nn::util::Crc32InitialValue;
    const char* digits = "123456789";
    for (s32 i = 0; i < 9; ++i) crc = nn::util::UpdateCrc32c(crc, static_cast<u8>(digits[i]));
    NN_TEST_CHECK(~crc == 0xe3069283u);
    // eight bytes at once equal eight single-byte steps
    const u64 word = 0x0807060504030201ull;
    u32 bytewise = nn::util::Crc32InitialValue;
    for (s32 i = 0; i < 8; ++i) bytewise = nn::util::UpdateCrc32c(bytewise, static_cast<u8>(word >> (8 * i)));
    NN_TEST_CHECK(nn::util::UpdateCrc32c(nn::util::Crc32InitialValue, word) == bytewise);
    bytewise = nn::util::Crc32InitialValue;
    for (s32 i = 0; i < 8; ++i) bytewise = nn::util::UpdateCrc32(bytewise, static_cast<u8>(word >> (8 * i)));
    NN_TEST_CHECK(nn::util::UpdateCrc32(nn::util::Crc32InitialValue, word) == bytewise);
    // MurmurHash3_x86_32 reference values
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("", 0u) == 0u);
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("", 1u) == 0x514e28b7u);
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("Hello, world!", 1234u) == 0xfaf6cdb3u);
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("The quick brown fox jumps over the lazy dog", 0x9747b28cu) ==
                  0x2fa826cdu);
}

void TestMatrices() {
    using namespace nn::util;
    MatrixRowMajor4x3f a = {{{0.0f, -1.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, 1.0f, 3.0f}}};
    MatrixRowMajor4x3f b = {{{2.0f, 0.0f, 0.0f, 4.0f}, {0.0f, 2.0f, 0.0f, 5.0f}, {0.0f, 0.0f, 2.0f, 6.0f}}};
    const MatrixRowMajor4x3f ab = MatrixMultiply(a, b);
    Float3 p = {1.0f, 1.0f, 1.0f};
    Float3 viaB, viaAB, viaA;
    viaB = VectorTransform(p, b);
    viaA = VectorTransform(viaB, a);
    viaAB = VectorTransform(p, ab);
    NN_TEST_NEAR(viaAB.x, viaA.x, 1e-5f);
    NN_TEST_NEAR(viaAB.y, viaA.y, 1e-5f);
    NN_TEST_NEAR(viaAB.z, viaA.z, 1e-5f);

    const MatrixColumnMajor4x3f col = a.ToColumnMajor();
    const Float3 viaCol = VectorTransform(p, col);
    const Float3 viaRow = VectorTransform(p, a);
    NN_TEST_CHECK(viaCol.x == viaRow.x && viaCol.y == viaRow.y && viaCol.z == viaRow.z);
    const MatrixRowMajor4x3f back = col.ToRowMajor();
    NN_TEST_CHECK(std::memcmp(&back, &a, sizeof(a)) == 0);

    const Float3 dir = VectorTransformNormal({1.0f, 0.0f, 0.0f}, a);
    NN_TEST_CHECK(dir.x == 0.0f && dir.y == 1.0f && dir.z == 0.0f);

    const MatrixRowMajor4x4f m44 = a.ToRowMajor4x4();
    MatrixRowMajor4x4f prod = MatrixMultiply(m44, MatrixRowMajor4x4f::Identity());
    NN_TEST_CHECK(std::memcmp(&prod, &m44, sizeof(m44)) == 0);
    const MatrixRowMajor4x4f t = m44.Transposed();
    NN_TEST_CHECK(t.m[3][0] == 1.0f && t.m[0][3] == 0.0f);
    Float3 coord;
    MatrixRowMajor4x4f persp = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                                 {0.0f, 0.0f, 0.5f, 0.0f}}};
    coord = VectorTransformCoord({2.0f, 4.0f, 4.0f}, persp);
    NN_TEST_NEAR(coord.x, 1.0f, 1e-6f);
    NN_TEST_NEAR(coord.y, 2.0f, 1e-6f);

    Float3 mn, mx, lerp;
    mn = VectorMinimum({1.0f, 5.0f, -2.0f}, {3.0f, 2.0f, -1.0f});
    mx = VectorMaximum({1.0f, 5.0f, -2.0f}, {3.0f, 2.0f, -1.0f});
    NN_TEST_CHECK(mn.x == 1.0f && mn.y == 2.0f && mn.z == -2.0f);
    NN_TEST_CHECK(mx.x == 3.0f && mx.y == 5.0f && mx.z == -1.0f);
    lerp = VectorLerp({0.0f, 0.0f, 0.0f}, {2.0f, 4.0f, 8.0f}, 0.25f);
    NN_TEST_CHECK(lerp.x == 0.5f && lerp.y == 1.0f && lerp.z == 2.0f);
    NN_TEST_NEAR(VectorLength({3.0f, 4.0f, 0.0f}), 5.0f, 1e-6f);
    NN_TEST_NEAR(VectorDistance({1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 3.0f}), 2.0f, 1e-6f);
}

void TestBytePtr() {
    u32 words[4] = {1u, 2u, 3u, 4u};
    nn::util::BytePtr p(words, 8);
    NN_TEST_CHECK(*p.Get<u32>() == 3u);
    p.Advance(4);
    NN_TEST_CHECK(*p.Get<u32>() == 4u);
    nn::util::ConstBytePtr c(words);
    NN_TEST_CHECK(*c.Advance(4).Get<u32>() == 2u);
}

void TestSafeString() {
    static_assert(sizeof(sead::FixedSafeString<0x40>) == 0x50);
    static_assert(sizeof(sead::FixedSafeString<0x100>) == 0x110);
    sead::FixedSafeString<8> s;
    NN_TEST_CHECK(s.isEmpty());
    NN_TEST_CHECK(s.copy("abcdefghij") == 7);
    NN_TEST_CHECK(std::strcmp(s.cstr(), "abcdefg") == 0);
    s.format("%d-%d", 12, 34);
    NN_TEST_CHECK(std::strcmp(s.cstr(), "12-34") == 0);
    NN_TEST_CHECK(s.calcLength() == 5);
    sead::FixedSafeString<8> t(s);
    NN_TEST_CHECK(t.isEqual(s) && t.cstr() != s.cstr());
}

void TestCamera() {
    sead::LookAtCamera camera({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    camera.updateViewMatrix();
    nn::util::Float3 pos, look, right, up, cam, world;
    pos = camera.getWorldPosByMatrix();
    look = camera.getLookVectorByMatrix();
    right = camera.getRightVectorByMatrix();
    up = camera.getUpVectorByMatrix();
    NN_TEST_NEAR(pos.z, 10.0f, 1e-4f);
    NN_TEST_NEAR(look.z, -1.0f, 1e-5f);
    NN_TEST_NEAR(right.x, 1.0f, 1e-5f);
    NN_TEST_NEAR(up.y, 1.0f, 1e-5f);
    cam = camera.worldPosToCameraPosByMatrix({1.0f, 2.0f, 0.0f});
    NN_TEST_NEAR(cam.x, 1.0f, 1e-5f);
    NN_TEST_NEAR(cam.y, 2.0f, 1e-5f);
    NN_TEST_NEAR(cam.z, -10.0f, 1e-4f);
    world = camera.cameraPosToWorldPosByMatrix(cam);
    NN_TEST_NEAR(world.x, 1.0f, 1e-4f);
    NN_TEST_NEAR(world.y, 2.0f, 1e-4f);
    NN_TEST_NEAR(world.z, 0.0f, 1e-4f);
}

// The engine's offsets of the (polymorphic) parameter classes.
struct ShadowParams : agl::utl::IParameterObj {
    agl::utl::Parameter<s32> cascadeNum;              // +0x38
    agl::utl::Parameter<bool> depthClamp;             // +0x58
    agl::utl::Parameter<f32> sameEpsilon;             // +0x78
    agl::utl::Parameter<nn::util::Float3> offset;     // +0x98
    agl::utl::Parameter<nn::util::Float4> color;      // +0xc0
};
static_assert(sizeof(agl::utl::Parameter<nn::util::Float3>) == 0x28);
static_assert(sizeof(agl::utl::Parameter<nn::util::Float4>) == 0x28);
static_assert(NN_OFFSETOF(ShadowParams, depthClamp) == 0x58);
static_assert(NN_OFFSETOF(ShadowParams, offset) == 0x98);
static_assert(NN_OFFSETOF(ShadowParams, color) == 0xc0);

struct TestLayer : agl::utl::IParameterIO {
    TestLayer() : IParameterIO("aglsdw", 0) {}
    ShadowParams params;  // +0x1c0
};
static_assert(NN_OFFSETOF(TestLayer, params) == 0x1c0);

void TestParameters() {
    using namespace agl::utl;
    NN_TEST_CHECK(CalcParameterNameHash("param_root") == nn::util::CalculateCrc32("param_root"));
    NN_TEST_CHECK(CalcParameterNameHash("") == 0u);
    Parameter<f32> unnamed;
    NN_TEST_CHECK(unnamed.getNameHash() == nn::util::CalculateCrc32("default"));

    TestLayer layer;
    NN_TEST_CHECK(std::strcmp(layer.getType(), "aglsdw") == 0);
    NN_TEST_CHECK(layer.getNameHash() == nn::util::CalculateCrc32("param_root"));
    ShadowParams& p = layer.params;
    p.cascadeNum.setValue(4);
    p.cascadeNum.initializeParameter("cascade_num", "", "", &p);
    p.depthClamp.setValue(true);
    p.depthClamp.initializeParameter("depth_clamp", "", "", &p);
    p.sameEpsilon.setValue(0.05f);
    p.sameEpsilon.initializeParameter("same_point_epsilon", "", "", &p);
    NN_TEST_CHECK(p.getParameterCount() == 3);
    NN_TEST_CHECK(p.getFirstParameter() == &p.cascadeNum);
    NN_TEST_CHECK(p.cascadeNum.getNext() == &p.depthClamp && p.sameEpsilon.getNext() == nullptr);
    const ParameterBase* found = p.findParameter(CalcParameterNameHash("same_point_epsilon"));
    NN_TEST_CHECK(found == &p.sameEpsilon);
    NN_TEST_CHECK(static_cast<const Parameter<f32>*>(found)->ref() == 0.05f);
    NN_TEST_CHECK(p.findParameter(CalcParameterNameHash("missing")) == nullptr);

    IParameterObj other;
    layer.addObj(&p, "sdw");
    layer.addObj(&other, "general");
    NN_TEST_CHECK(layer.getFirstObj() == &p && p.getNext() == &other);
    NN_TEST_CHECK(layer.findObj(CalcParameterNameHash("general")) == &other);
    NN_TEST_CHECK(other.getNameHash() == nn::util::CalculateCrc32("general"));
}

template <typename T>
void Poke(void* pObject, usize offset, const T& value) {
    std::memcpy(static_cast<u8*>(pObject) + offset, &value, sizeof(value));
}

void TestGpuMemoryAndTargets() {
    // A heap pool with its storage at S, its MemoryPool's owner the heap, mapped at M; a block 0x300 into S.
    static u8 storage[0x1000];
    static u8 mapping[0x10];
    agl::detail::MemoryPoolHeap heap;
    Poke(&heap, 0x18, static_cast<void*>(storage));
    Poke(&heap, 0x40 + 0x100, static_cast<void*>(mapping));
    Poke(&heap, 0x40 + 0x108, 0x80000000u | 4u);
    Poke(&heap, 0x40 + 0x110, &heap);
    agl::GPUMemBlockBase block;
    Poke(&block, 0x08, static_cast<void*>(storage + 0x300));
    Poke(&block, 0x10, &heap.GetMemoryPool());
    NN_TEST_CHECK(block.GetMemoryPool()->GetCpuAddress() == mapping);
    NN_TEST_CHECK(block.GetMemoryPool()->GetNvnFlags() == 4u && block.GetMemoryPool()->IsInitialized());
    NN_TEST_CHECK(block.GetMemoryPoolOffset() == 0x300u);
    agl::detail::MemoryPool standalone;
    Poke(&block, 0x10, &standalone);
    NN_TEST_CHECK(block.GetMemoryPoolOffset() == 0u);

    agl::RenderTargetColor color;
    NN_TEST_CHECK(!color.HasTexture());
    agl::RenderBuffer buffer;
    buffer.SetRenderTargetColor(3, &color);
    NN_TEST_CHECK(buffer.GetRenderTargetColor(3) == &color && buffer.GetRenderTargetDepth() == nullptr);
    agl::TextureData texture;
    NN_TEST_CHECK(texture.textureId == agl::TextureData::NoTexture);
}

// Ranges added to a line of numbers: each part free once, and what is there already refused
void TestNumberLineAllocator() {
    alignas(nn::mem::NumberLineAllocator) u8 storage[sizeof(nn::mem::NumberLineAllocator)] = {};
    auto& allocator = *reinterpret_cast<nn::mem::NumberLineAllocator*>(storage);
    allocator.Initialize({}, nullptr, {}, nullptr, true);
    NN_TEST_CHECK(allocator.GetTotalFreeSize() == 0);
    NN_TEST_CHECK(allocator.AddRange(100, 200));    // out of the middle
    NN_TEST_CHECK(allocator.GetTotalFreeSize() == 100);
    NN_TEST_CHECK(!allocator.AddRange(150, 160));
    NN_TEST_CHECK(!allocator.AddRange(50, 150));
    NN_TEST_CHECK(allocator.AddRange(0, 50));       // from the start
    NN_TEST_CHECK(allocator.AddRange(60, 100));     // up to the end of a part
    NN_TEST_CHECK(allocator.AddRange(50, 60));      // all of a part
    NN_TEST_CHECK(allocator.GetTotalFreeSize() == 200);
    NN_TEST_CHECK(allocator.AddRange(300, 301));    // (one number: the first list)
    NN_TEST_CHECK(allocator.GetTotalFreeSize() == 201);
    NN_TEST_CHECK(allocator.AddRange(200, 300));    // (then 0 to 301 joined: more than 256)
    NN_TEST_CHECK(allocator.AddRange(0x8000, 0x1000000));
    NN_TEST_CHECK(!allocator.AddRange(0, 301));
    NN_TEST_CHECK(allocator.GetTotalFreeSize() == 301 + 0x1000000 - 0x8000);
    allocator.SetAllocationMode(nn::mem::NumberLineAllocator::AllocationMode::CoalesceAdjacentArea);
}

}  // namespace

// (the game's callbacks)
void* nn::mem::NumberLineAllocator::CallMalloc(engine::GuestCode, u64 size, CallbackParam*) { return ::operator new(size); }
void nn::mem::NumberLineAllocator::CallFree(engine::GuestCode, u8* pMemory, CallbackParam*) { ::operator delete(pMemory); }

int main() {
    TestNumberLineAllocator();
    TestGpuMemoryAndTargets();
    TestParameters();
    TestFormats();
    TestNvnEnums();
    TestFloat16();
    TestHashes();
    TestMatrices();
    TestBytePtr();
    TestEnumFlags();
    TestSafeString();
    TestCamera();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
