// Compares gsys::ShapeBlock::Update and BlockShape::WriteElement / GetUniform (libs/src/gsys/gsys_ShapeBlock.cpp) with the
// engine's 0x8034fc80, 0x8356b440 and 0x8356c200 from emu.py, in place. Every word is compared exactly.
// Some shapes have their own WriteElement or GetUniform: stand-ins, logged. The block's alignment is the test's, the
// uniform block's or the storage block's.
// Coverage 242 / 246 (the rest: an alignment function that changes between two calls). All 25 planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh shape_block [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ShapeBlock.h"

using namespace arena;

enum Tag : uint32_t { T_WRITE = 1, T_UNIFORM };

namespace nn::gfx {
void CommandBuffer::Barrier(u32) { std::abort(); }   // never called
}  // namespace nn::gfx

struct OwnUniform final : gsys::BlockShape {
    gsys::ShapeUniform GetUniform() const override {
        gsys::ShapeUniform uniform;
        const uint64_t* w = next(T_UNIFORM, {u(this)});
        if (w != nullptr) for (int i = 0; i < 8; i++) reinterpret_cast<uint32_t*>(&uniform)[i] = static_cast<uint32_t>(w[1 + i]);
        return uniform;
    }
};
struct OwnWrite final : gsys::BlockShape {
    void WriteElement(const agl::UniformBlock& block, u32 element) const override { next(T_WRITE, {u(this), u(&block), element}); }
};

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& shapes = at<gsys::ShapeBlock>(k.a[0]);
        static const gsys::BlockShape plain;
        static const OwnUniform ownUniform;
        static const OwnWrite ownWrite;
        static const agl::UniformBlock uniform;
        static const agl::ShaderStorageBlock storage;
        const gsys::BlockShape* const kinds[] = {&plain, &ownUniform, &ownWrite};
        const auto* pKinds = &at<uint64_t>(k.a[2]);
        for (uint32_t i = 0; i < shapes.shapeCount; i++) put_vtable(u(shapes.ppShapes[i]), kinds[pKinds[i]]);
        if (k.a[1] == 1) put_vtable(u(&shapes.block), &uniform);
        else if (k.a[1] == 2) put_vtable(u(&shapes.block), &storage);
        else block(&shapes.block);
        shapes.Update();
    });
}
