// The curve functions of Float4 values (vfx_CurveTable.h)
#define VFX_CURVE_TABLE_SHARD
#define CURVE_SHARD_Float4 CURVE_ENTRY
#include "vfx_CurveTable.h"

namespace nn::vfx::curve_table {
namespace {
const CurveGroup kGroups[] = {
#include "vfx_CurveIds.h"
};
}  // namespace

Groups GroupsOfFloat4() { return {kGroups, std::size(kGroups)}; }

}  // namespace nn::vfx::curve_table
