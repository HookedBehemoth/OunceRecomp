#pragma once

#include "nn/vfx/vfx_Renderer.h"

namespace nn::vfx {

class Random;

/// f_81464bc0: turns +y to the axis (0 +x, 1 -x, 2 +y, 3 -y, 4 +z, 5 -z) by the shortest rotation
void RotateYToAxis(nn::util::Float3* pVector, s32 axisType);
/// f_81464360: a point of the ring at the angle's sine and cosine, and a random point of a ball around it
void CalcRingPosition(nn::util::Float3* pOut, f32 sinA, f32 cosA, const nn::util::Float3& radius,
                      const nn::util::Float3& scale, f32 jitter, Random* pRandom);

/// EmitterShapeCircleFillModule (0x9bdf2ec70b0fa1d1, f_81288030 / f_81288160).
class EmitterShapeCircleFillModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const f32* m_pArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const nn::util::Float3* m_pShapeScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeDiscModule (0x930f3d6f92fd443f, f_81284a90 / f_81284bf0).
class EmitterShapeDiscModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const f32* m_pArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const nn::util::Float3* m_pShapeScale = nullptr;
    const f32* m_pJitter = nullptr;
    const f32* m_pVoidRatio = nullptr;
};

/// EmitterShapeCircleModule (0xd1791ae4e93b5d91, f_81280c20 / f_81280d90).
class EmitterShapeCircleModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const f32* m_pArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeCylinderModule (0x50a4f4964493e6b3, f_8127b660 / f_8127b810).
class EmitterShapeCylinderModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const f32* m_pArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
    const f32* m_pVoidRatio = nullptr;
};

/// EmitterShapeLineModule (0xf0e0053b8cd4a575, f_81281060 / f_81281160).
class EmitterShapeLineModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const f32* m_pLength = nullptr;
    const f32* m_pCenterPosition = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeBoxSurfaceModule (0x3d3d890217266970, f_8127c0d0 / f_8127c1a0).
class EmitterShapeBoxSurfaceModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pSideLength = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeBoxModule (0xaa01da3a517f7b54, f_8128cb80 / f_8128cc30).
class EmitterShapeBoxModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pSideLength = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeBoxFillModule (0x7269e89d28751fdd, f_81287aa0 / f_81287b80).
class EmitterShapeBoxFillModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pSideLength = nullptr;
    const f32* m_pVoidRatio = nullptr;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeSphereModule (0x93296345e60228c8, f_8127f920 / f_8127fb40).
class EmitterShapeSphereModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const s32* m_pArcOpeningType = nullptr;
    const f32* m_pLongitudeArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const s32* m_pLatitudeAxisType = nullptr;
    const f32* m_pLatitudeArc = nullptr;
    const nn::util::Float3* m_pShapeScale = nullptr;
    const f32* m_pJitter = nullptr;
};

/// EmitterShapeSphereFillModule (0x50c44e2a5fbfa32c, f_812828f0 / f_81282c20).
class EmitterShapeSphereFillModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;
    const s32* m_pArcOpeningType = nullptr;
    const f32* m_pLongitudeArc = nullptr;
    const f32* m_pStartArc = nullptr;
    const u8* m_pIsStartArcRandom = nullptr;
    const f32* m_pLongitudeVoidRatio = nullptr;
    const s32* m_pLatitudeAxisType = nullptr;
    const f32* m_pLatitudeArc = nullptr;
    const f32* m_pLatitudeVoidRatio = nullptr;
    const nn::util::Float3* m_pShapeScale = nullptr;
    const f32* m_pJitter = nullptr;
};

}  // namespace nn::vfx
