#include "game/game_AttackPoints.h"

#include <bit>
#include <cmath>

#include "engine/engine_Calls.h"
#include "engine/engine_GameParameterList.h"
#include "game/game_ActorModelCalc.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_ModelGroup.h"
#include "nn/util/util_Math.h"
#include "settings/AttackPoint.h"
#include "settings/PlayerGameParam.h"

namespace game {

namespace {

constexpr u32 NoPosition = 0x7fc00000;   // the NaN in x that says so
constexpr f32 Infinity = std::bit_cast<f32>(0x7f800000);

bool IsNone(const nn::util::Float3& v) { return std::bit_cast<u32>(v.x) == NoPosition; }

nn::util::Float3 Subtract(const nn::util::Float3& a, const nn::util::Float3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

f32 CalcLength(const nn::util::Float3& v) {
    return std::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.y, v.y, v.x * v.x)));
}

/// The length and the unit vector; a length of next to nothing: zeros
f32 Normalize(nn::util::Float3* pUnit, nn::util::Float3 v) {
    constexpr f32 Smallest = 0x1.99999ap-44f;
    constexpr f32 Down = 0x1.279a76p-65f;   // for a length whose square is no number any more
    constexpr f32 Up = 0x1.bb67acp+64f;
    f32 length = CalcLength(v);
    if (length <= Smallest) {
        *pUnit = {0.0f, 0.0f, 0.0f};
        return 0.0f;
    }
    f32 scale = 1.0f;
    if (length == Infinity) {
        v = {v.x * Down, v.y * Down, v.z * Down};
        length = CalcLength(v);
        scale = Up;
    }
    const f32 inverse = 1.0f / length;
    *pUnit = {inverse * v.x, inverse * v.y, inverse * v.z};
    return scale == 1.0f ? length : length * scale;
}

/// Whether the player is the child (the parts' own word on it first)
bool IsChild(const ActorFadeOwner& player) {
    constexpr u32 PlayerGameParamKey = 0x6b7e094a;
    const ActorFadeModelHolder& holder = *player.pModelHolder;
    if (holder.pParts != nullptr && (holder.pParts->hasIsChild & 1) != 0) return (holder.pParts->isChild & 1) != 0;
    const void* pParam = holder.pGameParameters != nullptr ? holder.pGameParameters->list.Find(PlayerGameParamKey) : nullptr;
    if (pParam == nullptr) {
        const char* const pName = "game__player__PlayerGameParam";
        const u64 key = reinterpret_cast<u64>(pName);
        pParam = gsys::FindEnvValue(&key);
    }
    return (static_cast<const player::PlayerGameParam*>(pParam)->IsChild() & 1) != 0;
}

}  // namespace

nn::util::Float3 ActorPositions::CalcPosition(const apc::ActorPositionData& data, u32 index) const {
    if (index < fixedCount && !IsNone(pFixedPositions[index])) return pFixedPositions[index];
    const Origin& origin = pOrigins[index < count ? index : 0];
    nn::util::MatrixRowMajor4x3f m;
    if (origin.model == -1 || origin.bone == -1) {
        const nn::util::Float3& scale = pActor->scale;
        for (s32 row = 0; row < 3; ++row) {
            const nn::util::Float3& r = pActor->rotation[row];
            m.m[row][0] = r.x * scale.x;
            m.m[row][1] = r.y * scale.y;
            m.m[row][2] = r.z * scale.z;
        }
        m.SetTranslation(pActor->position);
    } else {
        const gsys::ModelGroup& group = *pActor->pModelHolder->pModelSource->GetGroup();
        group.ppHeads[origin.model]->pUnit->CalcBoneWorldMatrix(&m, origin.bone);
    }
    const nn::util::Float3& offset = data.PositionOffset();
    const auto transform = [&](s32 row) {
        const f32* p = m.m[row];
        return nn::util::math::fma(p[2], offset.z, nn::util::math::fma(p[1], offset.y, nn::util::math::fma(p[0], offset.x, p[3])));
    };
    return {transform(0), transform(1), transform(2)};
}

bool ActorPositions::FindNearestAttackPoint(NearestAttackPoint* pOut, const nn::util::Float3& attacker, AttackerSize size) const {
    constexpr f32 ReachMargin = -0x1.47ae14p-7f;   // 1 cm less than the distance
    if (pActor->pModelHolder == nullptr || pActor->pModelHolder->pModelSource == nullptr ||
        pActor->pModelHolder->pModelSource->GetGroup() == nullptr) {
        return false;
    }
    const auto& points = pParam->ActorPositionData();
    f32 nearest = 3.4028235e+38f;
    bool isFound = false;
    for (u32 i = 0; i < count; ++i) {
        const u32 bit = 1u << (i & 31);
        const auto* pPoint = static_cast<const apc::AttackPoint*>(agl::utl::ParameterObjHeader::Of(&points.At(static_cast<s32>(i)))
                .Cast(engine::MakeTypeObject(apc::AttackPoint::s_pType, apc::AttackPoint::s_pTypeVtable)));
        if (pPoint == nullptr || (disabledA[i >> 5] & bit) != 0 || (disabledB[i >> 5] & bit) != 0) continue;
        const auto pointSize = static_cast<AttackerSize>(pPoint->CharactorSizeType());
        if (size != AttackerSize::Any && pointSize != AttackerSize::Any && pointSize != size) continue;

        const nn::util::Float3 position = CalcPosition(*pPoint, i);
        nn::util::Float3 direction;
        const f32 distance = Normalize(&direction, Subtract(position, attacker));
        if (!(distance < nearest)) continue;
        const f32 attackable = pPoint->AttackableDistance();
        const f32 most = distance + ReachMargin;
        const f32 reach = attackable < most ? attackable : most;
        pOut->position = {nn::util::math::fma(-reach, direction.x, position.x), nn::util::math::fma(-reach, direction.y, position.y),
                          nn::util::math::fma(-reach, direction.z, position.z)};
        nn::util::Float3 unused;
        pOut->distance = Normalize(&unused, Subtract(pOut->position, attacker));
        pOut->direction = direction;
        nearest = distance;
        isFound = true;
    }
    return isFound;
}

bool CalcAttackPosition(nn::util::Float3* pOut, const ActorFadeOwner& player, const ActorFadeOwner& target) {
    const ActorPositions* pPositions = target.pModelHolder != nullptr ? target.pModelHolder->pPositions : nullptr;
    if (pPositions != nullptr) pPositions = pPositions->Cast(engine::MakeTypeObject(pActorPositionsType, pActorPositionsTypeVtable));
    if (pPositions == nullptr) {
        if (IsNone(target.position)) {
            *pOut = {0.0f, 0.0f, 0.0f};
            return false;
        }
        *pOut = target.position;
        return true;
    }
    *pOut = IsNone(pPositions->attackPosition) ? nn::util::Float3{0.0f, 0.0f, 0.0f} : pPositions->attackPosition;
    NearestAttackPoint point;
    if (pPositions->FindNearestAttackPoint(&point, player.position, IsChild(player) ? AttackerSize::Child : AttackerSize::Adult) &&
        !(CalcLength(Subtract(*pOut, player.position)) < point.distance)) {
        *pOut = point.position;
    }
    return true;
}

}  // namespace game
