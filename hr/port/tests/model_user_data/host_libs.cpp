// gsys::SetupModelUserData (with nn::util::ResDic::FindIndex) and gsys::SetupMaterialState24
// (libs/src/gsys/gsys_ModelSetup.cpp) against the engine's spans of model_instance_setup (emu.py): the whole info
// object; every material's state and flags and the set's flags. All exact (the deviations are copied).
// Build and run: LIBS=1 hr/port/tests/run.sh model_user_data [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "gsys/gsys_ModelUnit.h"

// (not called by the two steps)
namespace gsys {
u32 GetMaterialOptionBool(const MaterialResource*, const MaterialOptionName&) { std::abort(); }
void SetModelMaterialFade(PassUnit&, s32, u32, f32) { std::abort(); }
void SetModelActorInfo(PassUnit&) { std::abort(); }
void AllocShapeItemViewLists(SetupShapeItem&, void*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void CreateModelInstancing(SetupUnit&, const void*, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

namespace {
constexpr int kS = 6, kM = 6, kV = 20;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }

struct HostSetupUnit final : gsys::SetupUnit {
    s32 shapes = 0;
    s32 GetShapeItemCount() const override { return shapes; }
};
struct HostPassUnit final : gsys::PassUnit {
    s32 mats = 0;
    s32 GetMaterialCount() const override { return mats; }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        HostSetupUnit unit;
        unit.shapes = get<int32_t>();
        unit.lodCount = get<uint8_t>();
        const bool has_dic = get<uint8_t>() != 0;
        const uint32_t nn_ = get<uint32_t>();
        gsys::ShapeVertexFile vertex[kS];
        gsys::ShapeFile files[kS];
        gsys::ShapeResource res[kS];
        gsys::SetupShapeEntry entries[kS];
        for (int k = 0; k < kS; k++) {
            vertex[k].skinCount = get<uint8_t>();
            files[k].pVertex = &vertex[k], files[k].pResource = &res[k];
            res[k].pFile = &files[k];
            entries[k].pShape = &files[k];
        }
        unit.pShapeEntries = entries;
        gsys::ModelInfo info, want;
        rd(static_cast<void*>(&info), sizeof info);
        using Dic = nn::util::ResDic;
        std::vector<uint64_t> dic_words((sizeof(Dic) + sizeof(Dic::Entry) * nn_) / 8 + 1);
        Dic* dic = reinterpret_cast<Dic*>(dic_words.data());
        std::vector<std::vector<uint16_t>> keys(nn_);
        for (uint32_t i = 0; i < nn_; i++) {
            Dic::Entry& e = dic->entries[i];
            e.refBit = get<int32_t>();
            rd(e.children, 4);
            const uint16_t len = get<uint16_t>();
            keys[i].resize(len / 2 + 2);
            keys[i][0] = len;
            rd(&keys[i][1], len);
            e.pKey = reinterpret_cast<const nn::util::ResString*>(keys[i].data());
        }
        std::vector<gsys::ModelUserData> data(nn_ - 1);
        std::vector<std::vector<uint32_t>> values(nn_ - 1, std::vector<uint32_t>(kV));
        for (uint32_t i = 0; i + 1 < nn_; i++) {
            data[i].count = get<int32_t>();
            rd(values[i].data(), kV * 4);
            data[i].pValues = values[i].data();
        }
        gsys::ModelFile file;
        file.pUserData = data.data();
        file.pUserDataDic = has_dic ? dic : nullptr;
        unit.pFile = &file;
        gsys::SetupModelUserData(unit, info);
        rd(static_cast<void*>(&want), sizeof want);
        bool ok = std::memcmp(&info, &want, sizeof info) == 0;
        if (!ok && bad < 10) std::printf("case %u: the user data step differs (kind %u / %u, flags %08x / %08x)\n", c, info.kind, want.kind, info.flags, want.flags);

        HostPassUnit pass;
        pass.mats = get<int32_t>();
        const uint32_t flags = get<uint32_t>();
        const bool ptrs = get<uint8_t>() != 0;
        gsys::PassMaterialSet set;
        set.flags = get<uint8_t>();
        gsys::MaterialSetEntry mats[kM];
        gsys::ShadingParamCache cache[kM];
        gsys::MaterialShading shading[kM];
        gsys::Material materials[kM];
        const gsys::Material* pointers[kM];
        for (int m = 0; m < kM; m++) {
            mats[m].state = get<uint32_t>(), mats[m].flags = get<uint32_t>();
            const uint32_t w = get<uint32_t>();
            std::memcpy(&cache[m].flags208, &w, 2);   // (+0x208, +0x209)
            shading[m].pParams = &cache[m];
            const int at = ptrs ? kM - 1 - m : m;
            materials[at].pShading = &shading[m];
            pointers[m] = &materials[at];
        }
        set.pMaterials = mats;
        pass.pMaterialSet = &set;
        pass.pMaterials = materials;
        pass.ppMaterials = ptrs ? pointers : nullptr;
        gsys::SetupMaterialState24(pass, flags);
        bool ok2 = true;
        for (int m = 0; m < kM; m++) {
            const uint32_t s = get<uint32_t>(), fl = get<uint32_t>();
            ok2 &= mats[m].state == s && mats[m].flags == fl;
        }
        ok2 &= set.flags == get<uint8_t>();
        if (!ok2 && bad < 10) std::printf("case %u: the material state step differs\n", c);
        bad += !(ok && ok2);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
