// gsys::ApplyLightTimeTable, IsEnvBlockMaterialReset, IsProbePointFromModel (libs/src/gsys/gsys_ModelComponentCalls.cpp) and
// RegisterWaterVolumeModel (gsys_WaterVolumeRegister.cpp) against the engine's (emu.py). Exact; the mutex is counted as held or
// not (the engine locks it twice, the second time for the item).
// Build and run: LIBS=1 hr/port/tests/run.sh model_component_calls [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_Water.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
bool g_cast;
int g_held;
std::string g_calls;
gsys::ProbePointSceneList g_scenes;
}  // namespace
namespace nn::os {
void LockMutex(MutexType*) { g_held++; }
void UnlockMutex(MutexType*) { g_held--; }
}
namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) { return g_cast ? p : nullptr; }
}
namespace gsys {
const ProbePointSceneList* GetProbePointSceneList() { return &g_scenes; }
void ResetWaterVolumeItem(WaterVolumeItem&, s32 v) { if (v || g_held < 1) std::abort(); g_calls += '\3'; }
void SetWaterVolumeItemParams(WaterVolumeItem&) { if (g_held < 1) std::abort(); g_calls += '\4'; }
// (SetupUnit's defaults, not reached)
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, ops[4] = {};
    for (uint32_t c = 0; c < n; c++) {
        bool ok = true;
        auto check = [&](bool v, const char* what) {
            if (!v && ok) std::printf("case %u differs: %s\n", c, what);
            ok = ok && v;
        };
        const int op = get<uint8_t>();
        ops[op]++;
        if (op == 0) {
            gsys::ModelComponent comp;
            comp.envRatio = get<float>(), comp.flags120 = get<uint32_t>(), comp.flags = get<uint32_t>();
            const bool key = get<uint8_t>();
            const uint32_t hash = get<uint32_t>();
            gsys::SetupUnit setups[3];
            gsys::ModelUnitParams params[3];
            gsys::ModelInfo infos[3];
            gsys::ModelListUnit units[3];
            gsys::ModelListNode nodes[3][4];
            gsys::ModelList list;
            list.count = get<uint8_t>(), list.pUnits = units;
            for (int i = 0; i < 3; i++) infos[i].flags = get<uint32_t>(), params[i].pInfo = &infos[i], setups[i].pParams = &params[i], units[i].pSetup = &setups[i];
            int nn[3];
            for (int i = 0; i < 3; i++) {
                nn[i] = get<uint8_t>();
                for (int j = 0; j < nn[i]; j++) nodes[i][j].lightTimeKey = 7, nodes[i][j].pNext = j + 1 < nn[i] ? &nodes[i][j + 1] : nullptr;
                units[i].pNodes = nn[i] ? nodes[i] : nullptr;
            }
            gsys::ApplyLightTimeTable(comp, key ? &hash : nullptr, list);
            check(comp.envRatio == get<float>(), "ratio"), check(comp.flags120 == get<uint32_t>(), "flags120"), check(comp.flags == get<uint32_t>(), "flags");
            for (int i = 0; i < 3; i++) for (int j = 0; j < nn[i]; j++) check(nodes[i][j].lightTimeKey == get<uint32_t>(), "node");
        } else if (op == 1) {
            g_cast = get<uint8_t>();
            const int link = get<uint8_t>();
            gsys::EnvBlockParam nodes[3];
            agl::utl::ParameterNodeLink links[3];
            for (int i = 0; i < 3; i++) {
                gsys::EnvBlockParam& p = nodes[i];
                p.materialReset = get<uint8_t>(), p.noMaterialReset = get<uint8_t>(), p.ownNoMaterialReset = get<uint8_t>(), p.ownMaterialReset = get<uint8_t>();
                p.hasParent = link == 0 || i == 2 ? 0 : 1, p.pParentLink = link == 1 ? nullptr : &links[i], p.linkGeneration = 3;
                links[i].pObject = link == 3 ? nullptr : &nodes[i < 2 ? i + 1 : 2], links[i].generation = link == 2 ? 4 : 3;
            }
            gsys::ModelEnvBlock env;
            env.pParam = nodes;
            check(gsys::IsEnvBlockMaterialReset(env, {}) == (get<uint8_t>() != 0), "reset");
        } else if (op == 2) {
            const bool has = get<uint8_t>();
            gsys::ProbePointScene scene;
            gsys::ProbePointScene* scenes[4];
            g_scenes.count = get<int32_t>(), g_scenes.current = get<uint32_t>();
            const bool null = get<uint8_t>();
            scene.unk254 = get<int32_t>();
            for (auto& s : scenes) s = null ? nullptr : &scene;
            g_scenes.ppScenes = has ? scenes : nullptr;
            check(gsys::IsProbePointFromModel() == (get<uint8_t>() != 0), "from model");
        } else {
            const bool hasRes = get<uint8_t>(), hasRow = get<uint8_t>();
            const int mode = get<uint8_t>();
            gsys::WaterVolumeObject volumes;
            gsys::WaterVolumeItem item, *freeItems[3], *active[8] = {};
            volumes.freeCount = get<int32_t>(), volumes.activeCount = get<int32_t>(), volumes.activeCapacity = get<int32_t>();
            const bool null = get<uint8_t>();
            for (auto& p : freeItems) p = null ? nullptr : &item;
            volumes.ppFree = freeItems, volumes.ppActive = active;
            gsys::ActorInfoSwitches row;
            row.unk6f = get<uint8_t>(), row.noWaterVolume = get<uint8_t>();
            gsys::ModelActorResource res;
            res.unk88 = get<uint64_t>(), res.pRow = hasRow ? &row : nullptr;
            gsys::ModelActor actor;
            actor.pResource = hasRes ? &res : nullptr;
            item.pModel = reinterpret_cast<const gsys::WaterVolumeModel*>(1);
            item.unk68 = 0xcdcdcdcdcdcdcdcdull, item.flags = 0xcdcd;
            const uint32_t fill = 0xcdcdcdcd;
            std::memcpy(&item.height, &fill, 4);
            g_calls.clear(), g_held = 0;
            gsys::RegisterWaterVolumeModel(volumes, actor, mode);
            check(volumes.freeCount == get<int32_t>(), "free count"), check(volumes.activeCount == get<int32_t>(), "active count");
            for (int i = 0; i < 4; i++) check((active[i] != nullptr) == (get<uint8_t>() != 0), "active");
            const int nc = get<uint8_t>();
            std::string calls;
            int held = 0;
            bool locked = false;
            for (int i = 0; i < nc; i++) {
                const char k = (char)get<uint8_t>();
                if (k == 1) held++, locked = true;
                else if (k == 2) held--;
                else calls += k;
            }
            check(held == 0 && g_held == 0, "mutex"), check(calls == g_calls, "calls");
            (void)locked;
            check((item.pModelUnit == &actor) == (get<uint8_t>() != 0), "actor"), check((item.pModel == nullptr) == (get<uint8_t>() != 0), "model");
            check(item.unk68 == get<uint64_t>(), "unk68");
            const float h = get<float>();
            check(!std::memcmp(&h, &item.height, 4), "height"), check(item.flags == get<uint16_t>(), "item flags");
        }
        bad += !ok;
    }
    std::printf("ops %u %u %u %u\n%u cases, %u differ\n", ops[0], ops[1], ops[2], ops[3], n, bad);
    return bad != 0;
}
