// The libs side of the game data's expressions: game::GameData::EvaluateExpression on emu.py's tables (arena.h).
#include "port/tests/arena.h"

#include "game/game_GameData.h"

using namespace arena;

namespace {
struct Array : game::GameDataArray {
    void UnkVirtual00() override {}
    void UnkVirtual08() override {}
    void UnkVirtual10() override {}
    void UnkVirtual18() override {}
    int32_t GetCount() const override { return at<int32_t>(u(this) + 0x30); }
};
}  // namespace

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const auto& g = at<game::GameData>(k.a[0]);
        static const Array array;
        const auto tables = [](const auto& table) {
            for (uint32_t i = 0; i < table.count; i++) put_vtable(u(&table.pItems[i]), &array);
        };
        tables(g.boolArrays), tables(g.intArrays), tables(g.uintArrays), tables(g.enumArrays);
        if (g.EvaluateExpression(&at<bool>(k.a[1]), static_cast<uint32_t>(k.a[2])) != (k.result & 1)) fail("the result");
    });
}
