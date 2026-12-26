#include "gsys/gsys_BakeLightDraw.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <limits>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_UniformRing.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_BakeStream.h"
#include "nn/util/util_Math.h"

// The lights of a bake light file drawn as spheres and rectangles

namespace gsys {

namespace {

constexpr f32 kShortest = __builtin_bit_cast(f32, 0x29cccccdu);     // a vector is none below it
constexpr f32 kLeastAngle = 0.001f;
constexpr f32 kDegree = __builtin_bit_cast(f32, 0x3c8efa36u);   // (a step above pi / 180)
constexpr f32 kHalfPi = 1.5707964f;
constexpr f32 kRed = __builtin_bit_cast(f32, 0x3e990afeu);
constexpr f32 kGreen = __builtin_bit_cast(f32, 0x3f162c23u);
constexpr f32 kBlue = __builtin_bit_cast(f32, 0x3dea7371u);
// What an infinitely long vector is scaled by; for the view's direction it is negative
constexpr f32 kShrink = __builtin_bit_cast(f32, 0x1f13cd3bu);

struct Vector {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    explicit Vector(const f32 (&v)[3]) : x(v[0]), y(v[1]), z(v[2]) {}
    Vector(f32 newX, f32 newY, f32 newZ) : x(newX), y(newY), z(newZ) {}
    f32 GetLength() const { return nn::util::math::sqrt(nn::util::math::fma(z, z, nn::util::math::fma(y, y, x * x))); }
    Vector operator*(f32 scale) const { return {scale * x, scale * y, scale * z}; }
    Vector operator-(const Vector& other) const { return {x - other.x, y - other.y, z - other.z}; }
};

/// (the length decides before the sign and the scale)
Vector Normalize(const Vector& vector, f32 sign = 1.0f) {
    const f32 length = vector.GetLength();
    if (length <= kShortest) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        const Vector shrunk = vector * (sign * kShrink);
        return shrunk * (1.0f / shrunk.GetLength());
    }
    return Vector(sign * vector.x, sign * vector.y, sign * vector.z) * (1.0f / length);
}

f32 Clamp01(f32 value) { return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value; }

/// What the programs are given: a shape's place, its color and what it fades by
struct Block {
    f32 world[3][4] = {};
    f32 color[4] = {};          // +0x30
    f32 direction[3] = {};      // +0x40: of a spot
    f32 cosineOuter = 0.0f;
};
static_assert(sizeof(Block) == 0x50);
constexpr u64 kBlockSize = 0x40;

class Drawing {
public:
    Drawing(agl::DrawHolder& holder, const BakeLightDraw& object, const agl::ViewCamera& camera, f32 scale, bool isSameBrightness)
        : m_Holder(holder), m_Object(object), m_Camera(camera), m_Scale(scale), m_IsSameBrightness(isSameBrightness),
          m_Eye(camera.inverseView.m[0][3], camera.inverseView.m[1][3], camera.inverseView.m[2][3]),
          m_Forward(Normalize({camera.inverseView.m[0][2], camera.inverseView.m[1][2], camera.inverseView.m[2][2]}, -1.0f)),
          m_NearScale(1.0f / (object.nearEnd - object.nearBegin)), m_FarScale(1.0f / (object.farEnd - object.farBegin)) {
        // (the game reads them again for every light; nothing changes them during a draw)
        if (object.pSettings == nullptr || object.pSettings->pParam == nullptr) return;
        const BakeLightParam& param = *object.pSettings->pParam;
        m_Strength = param.GetStrength();
        m_LeastRadius = param.GetLeastRadius();
        m_MostRadius = param.GetMostRadius();
    }

    void Draw(const BakeLightLists::Point& light, const agl::ShaderProgram& program) const {
        const f32 radius = LimitRadius(light.radius);
        const Vector position(light.position);
        if (!IsVisible(position, radius)) return;
        const f32 fade = GetFade((position - m_Eye).GetLength());
        if (fade == 0.0f) return;
        Block block;
        SetSphere(block, position, radius);
        SetColor(block, light.color, m_Strength * (fade * m_Scale), fade);
        DrawShape(program, block, kBlockSize, true);
    }

    void Draw(const BakeLightLists::Spot& light, const agl::ShaderProgram& program) const {
        const f32 radius = LimitRadius(light.radius);
        const Vector position(light.position);
        if (!IsVisible(position, radius)) return;
        const f32 fade = GetFade((position - m_Eye).GetLength());
        if (fade == 0.0f) return;
        const f32 cosineInner = nn::util::math::cos(light.innerAngle * kDegree);
        const f32 cosineOuter = nn::util::math::cos((light.edgeAngle + light.innerAngle) * kDegree);
        const Vector away = Normalize(m_Eye - position);
        const f32 cosine = nn::util::math::fma(light.direction[2], away.z, nn::util::math::fma(light.direction[1], away.y, nn::util::math::fma(light.direction[0], away.x, -cosineOuter)));
        const f32 cone = Clamp01(cosine / nn::util::math::fmax(cosineInner - cosineOuter, kLeastAngle));
        if (cone == 0.0f) return;
        Block block;
        SetSphere(block, position, radius);
        SetColor(block, light.color, m_Strength * (fade * m_Scale) * cone, cone * fade);
        std::copy(light.direction, light.direction + 3, block.direction);
        block.cosineOuter = cosineOuter;
        DrawShape(program, block, sizeof block, true);
    }

    void Draw(const BakeLightLists::Area& light, const agl::ShaderProgram& program) const {
        const Vector normal = Normalize(Vector(light.normal));
        const Vector tangent = Normalize(Vector(light.tangent));
        const Vector position(light.position);
        const f32 radius = nn::util::math::sqrt(nn::util::math::fma(light.height, light.height, light.width * light.width));
        if (!IsVisible(position, radius)) return;
        const Vector offset = position - m_Eye;
        const f32 fade = GetFade(nn::util::math::fma(offset.z, m_Forward.z, nn::util::math::fma(offset.y, m_Forward.y, offset.x * m_Forward.x)));
        if (fade == 0.0f) return;
        const f32 edge = nn::util::math::cos(light.spread * kHalfPi);
        const f32 facing = nn::util::math::fma(normal.y, m_Forward.y, nn::util::math::fma(normal.z, m_Forward.z, edge));
        const f32 cone = Clamp01(nn::util::math::fma(-normal.x, m_Forward.x, -facing) / nn::util::math::fmax(1.0f - edge, kLeastAngle));
        if (cone == 0.0f) return;

        Block block;
        const Vector side(nn::util::math::fma(tangent.y, normal.z, -(tangent.z * normal.y)), nn::util::math::fma(tangent.z, normal.x, -(tangent.x * normal.z)),
                          nn::util::math::fma(tangent.x, normal.y, -(tangent.y * normal.x)));
        const f32 rows[3][4] = {{side.x, tangent.x, normal.x, position.x}, {side.y, tangent.y, normal.y, position.y},
                                {side.z, tangent.z, normal.z, position.z}};
        for (s32 i = 0; i < 3; i++) {
            block.world[i][0] = light.width * rows[i][0];
            block.world[i][1] = light.height * rows[i][1];
            block.world[i][2] = rows[i][2];
            block.world[i][3] = rows[i][3];
        }
        SetColor(block, light.color, m_Strength * m_Scale * (cone * fade), cone * fade);
        DrawShape(program, block, kBlockSize, false);
    }

private:
    f32 LimitRadius(f32 radius) const { return radius < m_LeastRadius ? m_LeastRadius : radius > m_MostRadius ? m_MostRadius : radius; }

    bool IsVisible(const Vector& position, f32 radius) const {
        const sead::Frustum& frustum = m_Camera.frustum;
        f32 view[3];
        for (s32 i = 0; i < 3; i++) {
            const auto axis = [&](s32 k) { return frustum.view44.m[k][i]; };   // (columns)
            view[i] = nn::util::math::fma(axis(2), position.z, nn::util::math::fma(axis(0), position.x, nn::util::math::fma(axis(1), position.y, axis(3))));
        }
        if (frustum.nearZ - radius > -view[2] || frustum.farZ < -view[2] - radius) return false;
        f32 most = -std::numeric_limits<f32>::infinity();
        for (const nn::util::Float4& plane : frustum.sidePlanes) {
            most = nn::util::Max(most, nn::util::math::fma(plane.z, view[2], nn::util::math::fma(plane.x, view[0], nn::util::math::fma(plane.y, view[1], -plane.w))));
        }
        return most < radius;
    }

    f32 GetFade(f32 distance) const {
        if (!NN_UTIL_HAS_ANY(m_Object.flags, BakeLightDrawFlag::Fades)) return 1.0f;
        f32 fade = 1.0f;
        if (NN_UTIL_HAS_ANY(m_Object.flags, BakeLightDrawFlag::FadesNear))
            fade = Clamp01((distance - m_Object.nearBegin) * m_NearScale);
        if (NN_UTIL_HAS_ANY(m_Object.flags, BakeLightDrawFlag::FadesFar))
            fade = (1.0f - Clamp01((distance - m_Object.farBegin) * m_FarScale)) * fade;
        return fade;
    }

    static void SetSphere(Block& block, const Vector& position, f32 radius) {
        const f32 center[3] = {position.x, position.y, position.z};
        for (s32 i = 0; i < 3; i++) {
            block.world[i][i] = radius + radius;
            block.world[i][3] = center[i];
        }
    }

    void SetColor(Block& block, const f32 (&color)[3], f32 strength, f32 fade) const {
        Vector made(color);
        if (m_IsSameBrightness) {
            const f32 brightness = nn::util::math::fma(made.z, kBlue, nn::util::math::fma(made.y, kGreen, made.x * kRed));
            if (brightness > 0.0f) made = made * (1.0f / brightness);
        }
        block.color[0] = strength * made.x;
        block.color[1] = strength * made.y;
        block.color[2] = strength * made.z;
        block.color[3] = fade;
    }

    void DrawShape(const agl::ShaderProgram& program, const Block& block, u64 size, bool isSphere) const {
        const agl::UniformBlock& uniforms = agl::GetUniformRing().Allocate(&block, size);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(uniforms, m_Holder, program.GetUniformBlockLocation(1), 0);
        // (a sphere, or the unit quad)
        const agl::PrimitiveShapeVertexArrays& arrays = agl::record::GetShapeVertexArrays();
        const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
        const agl::VertexArray& array = isSphere ? arrays.sphereLevelPositions : arrays.quadWithNormals;
        const auto& indices = isSphere ? meshes.sphere.levels[2].triangles : meshes.quad.triangles;
        agl::record::BindVertexStates(array, m_Holder);
        agl::record::BindVertexBuffers(array, m_Holder);
        agl::record::DrawIndices(indices, m_Holder, indices.primitive, 1);
    }

    agl::DrawHolder& m_Holder;
    const BakeLightDraw& m_Object;
    const agl::ViewCamera& m_Camera;
    f32 m_Scale;
    bool m_IsSameBrightness;
    Vector m_Eye;
    Vector m_Forward;
    f32 m_NearScale;
    f32 m_FarScale;
    f32 m_Strength = 0.0f;
    f32 m_LeastRadius = 0.0f;
    f32 m_MostRadius = 0.0f;
};

}  // namespace

const BakeLightParam* BakeLightParam::GetParent() const {
    if (pParent == nullptr || pLink == nullptr || pLink->id != linkId || pLink->pTarget == nullptr) return nullptr;
    return static_cast<const BakeLightParam*>(
        agl::utl::ParameterObjHeader::Of(pLink->pTarget).Cast(engine::MakeTypeObject(engine::pBakeLightParamType, engine::pParamTypeVtable)));
}

f32 BakeLightParam::Get(f32 BakeLightParam::*pValue, u8 BakeLightParam::*pFlags) const {
    const BakeLightParam* pParam = this;
    while ((pParam->*pFlags & 1) == 0) {
        const BakeLightParam* pNext = pParam->GetParent();
        if (pNext == nullptr) break;
        pParam = pNext;
    }
    return pParam->*pValue;
}

const BakeLightLists* BakeLightResourceManager::GetLists() {
    nn::os::LockMutex(&mutex);
    const engine::res::Resource* pResource = state == State::Loaded ? handle.GetResource() : nullptr;
    const void* pLists = pResource != nullptr
                             ? pResource->Cast(engine::MakeTypeObject(engine::pBakeLightResourceType, engine::pBakeLightResourceTypeVtable))
                             : nullptr;
    nn::os::UnlockMutex(&mutex);
    return static_cast<const BakeLightLists*>(pLists);
}

void BakeLightDraw::Draw(agl::DrawHolder& holder, const Views& views, u32 viewIndex, f32 scale, bool isSameBrightness) const {
    const RmScene* pScene = (s_pEnvPlayer)->pScene;
    if (pScene == nullptr) return;
    const BakeLightLists* pLists = pScene->pBakeLights->GetLists();
    if (pLists == nullptr) return;
    const Drawing drawing(holder, *this, views.pViews[viewIndex], scale, isSameBrightness);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    agl::record::Apply(state, holder);

    const auto drawAll = [&](u8 kind, const auto& list, u32 variation) {
        if ((kinds & kind) == 0 || list.count < 1) return;
        const agl::ShaderProgram& program = *pProgram->pVariations->GetVariation(variation);
        agl::record::BindProgram(program, holder);
        agl::ViewCamera& camera = views.pViews[viewIndex < views.count ? viewIndex : 0];
        camera.flags = camera.flags | agl::ViewCameraFlag::Used;
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(camera.viewBlock, holder, program.GetUniformBlockLocation(0), 0);
        for (s32 i = 0; i < list.count; i++) drawing.Draw(list.pItems[i], program);
    };
    drawAll(Kind_Points, pLists->points, 0);
    drawAll(Kind_Spots, pLists->spots, 1);
    drawAll(Kind_Areas, pLists->areas, 2);
}

}  // namespace gsys
