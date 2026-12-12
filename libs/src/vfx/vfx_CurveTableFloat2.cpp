// The curve functions of Float2 values (vfx_CurveTable.h)
#define VFX_CURVE_TABLE_SHARD
#define CURVE_SHARD_Float2 CURVE_ENTRY
#include "vfx_CurveTable.h"

namespace nn::vfx::curve_table {
namespace {
const CurveGroup kGroups[] = {
#include "vfx_CurveIds.h"
};
}  // namespace

Groups GroupsOfFloat2() { return {kGroups, std::size(kGroups)}; }

}  // namespace nn::vfx::curve_table
