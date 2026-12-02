// The libs/ test of nn::g3d::ResMesh::SetDrawState (g3d_ShapeObj.cpp) against emu.py's shape_draw_state_set 0x8044de80:
// the geometry mode, mesh kind, handle (and its release) and the 23 state keys, compared exactly.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "nn/g3d/g3d_ShapeObj.h"

namespace {
uint32_t g_released;
template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace
namespace nn::g3d {
void ReleaseShapeHandle(s32*) { g_released++; }
}  // namespace nn::g3d

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0;
    if (!f || !get(f, n)) return 2;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t v[9], handle, released, keys[23];
        uint8_t before[2], after[2];
        uint64_t s[23][2];
        if (!get(f, v) || !get(f, before) || !get(f, s) || !get(f, after) || !get(f, handle) || !get(f, released) || !get(f, keys)) return 2;
        nn::g3d::GeometryModeBytes bytes;
        bytes.unk06 = (uint8_t)v[1], bytes.unk07 = (uint8_t)v[2];
        nn::g3d::GeometryModeOwner owner;
        owner.pBytes = &bytes;
        nn::g3d::GeometryModeSource program;
        program.pOwner = v[0] ? &owner : nullptr;
        nn::g3d::ResMaterialProgram mp;
        mp.meshKindWord = v[4];
        const nn::g3d::ResMaterialProgram* list[1] = {&mp};
        nn::g3d::ResShapeMaterial mat;
        mat.programCount = (int32_t)v[3], mat.ppPrograms = list, mat.unk158 = (uint8_t)v[5], mat.unk15a = (uint8_t)v[6];
        nn::g3d::ResMesh m;
        m.geometryMode = static_cast<decltype(m.geometryMode)>(before[0]), m.meshKind = static_cast<nn::g3d::MeshKind>(before[1]);
        m.handle = (int32_t)v[7], m.nameHash = v[8];
        for (int k = 0; k < 23; k++) {
            m.slots[k].pProgram = k == 0 ? (s[0][0] ? &program : nullptr) : reinterpret_cast<const nn::g3d::GeometryModeSource*>(s[k][0]);
            m.slots[k].pProgramObject = reinterpret_cast<decltype(m.slots[k].pProgramObject)>(s[k][1]);
        }
        g_released = 0;
        m.SetDrawState(mat);
        bool ok = (uint8_t)m.geometryMode == after[0] && (uint8_t)m.meshKind == after[1] && (uint32_t)m.handle == handle && g_released == released;
        for (int k = 0; k < 23; k++) ok = ok && m.slots[k].stateKey == keys[k];
        if (!ok && differ++ < 5) std::printf("case %u\n", c);
    }
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
