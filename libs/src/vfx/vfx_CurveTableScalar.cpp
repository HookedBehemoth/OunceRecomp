// The curve functions of floats, integers and bools (vfx_CurveTable.h)
#define VFX_CURVE_TABLE_SHARD
#define CURVE_SHARD_Float CURVE_ENTRY
#define CURVE_SHARD_Int CURVE_ENTRY
#define CURVE_SHARD_Bool CURVE_ENTRY
#include "vfx_CurveTable.h"

namespace nn::vfx::curve_table {
namespace {
const CurveGroup kGroups[] = {
#include "vfx_CurveIds.h"
};
}  // namespace

Groups GroupsOfScalars() { return {kGroups, std::size(kGroups)}; }

}  // namespace nn::vfx::curve_table
