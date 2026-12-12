// The curve functions of matrices (vfx_CurveTable.h)
#define VFX_CURVE_TABLE_SHARD
#define CURVE_SHARD_Matrix CURVE_ENTRY
#include "vfx_CurveTable.h"

namespace nn::vfx::curve_table {
namespace {
const CurveGroup kGroups[] = {
#include "vfx_CurveIds.h"
};
}  // namespace

Groups GroupsOfMatrices() { return {kGroups, std::size(kGroups)}; }

}  // namespace nn::vfx::curve_table
