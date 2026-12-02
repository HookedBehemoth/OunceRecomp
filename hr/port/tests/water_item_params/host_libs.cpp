// gsys::SetWaterVolumeItemParams (libs/src/gsys/gsys_WaterVolumeItem.cpp) against water_volume_item_params (emu.py). Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh water_item_params [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_Water.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
gsys::ModelControllerParams g_params;
template <class T> struct Store { typename gsys::ControllerValues<T>::Slot slots[5]; T values[4]; };
template <class T> void load(gsys::ControllerValues<T>& v, Store<T>& s) {
    const int cap = get<uint8_t>();
    v.count = get<uint8_t>();
    const bool hasv = get<uint8_t>(), hass = get<uint8_t>();
    v.slotCount = (u32)cap, v.pValues = hasv ? s.values : nullptr, v.pSlots = hass ? s.slots : nullptr;
    for (int i = 0; i < cap; i++) s.slots[i].key = get<uint32_t>(), s.slots[i].index = get<int32_t>();
    rd(s.values, sizeof s.values);
}
}  // namespace
namespace gsys {
const ModelControllerParams& GetDefaultControllerParams() { return g_params; }
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const bool actorKind = get<uint8_t>(), hasSw = get<uint8_t>();
        const int state = get<uint8_t>();
        gsys::ActorInfoSwitches sw;
        sw.waterFogType1 = get<uint8_t>(), sw.waterFogType4 = get<uint8_t>(), sw.waterFogType2 = get<uint8_t>(), sw.waterFogType3 = get<uint8_t>();
        gsys::WaterVolumeItem item;
        item.flags = get<uint16_t>(), item.fogType = 99, item.causticsRatio = 99;
        Store<int32_t> si; Store<float> sf; Store<uint8_t> sb;
        load(g_params.ints, si), load(g_params.floats, sf), load(g_params.bools, sb);
        gsys::ModelActorResource res;
        res.pRow = hasSw ? &sw : nullptr;
        gsys::ActorModel model;
        model.hasResource = state >= 2, model.pController = state == 2 ? nullptr : &g_params;
        gsys::ModelActor actor;
        actor.pResource = &res, actor.pModel = state ? &model : nullptr;
        gsys::ActorInfoRecord info;
        info.pSwitches = res.pRow;
        gsys::WaterVolumeSource src;
        src.pInfo = &info;
        std::vector<uint8_t> data(get<uint16_t>());
        src.params.nodeOffset = get<uint32_t>(), src.params.type = get<uint8_t>();
        rd(data.data(), data.size());
        src.params.pFile = data.data();
        item.pSource = &src, item.pModelUnit = actorKind ? &actor : nullptr;
        gsys::SetWaterVolumeItemParams(item);
        const int32_t fog = get<int32_t>(); const float caustics = get<float>(); const uint16_t flags = get<uint16_t>();
        if (fog != item.fogType || std::memcmp(&caustics, &item.causticsRatio, 4) || flags != item.flags)
            std::printf("case %u (actor %d): fog %d/%d caustics %g/%g flags %x/%x\n", c, actorKind, fog, item.fogType, (double)caustics, (double)item.causticsRatio, flags, item.flags), bad++;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
