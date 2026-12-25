#pragma once

#include "agl/agl_ViewCamera.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {
struct DrawHolder;
struct ShaderProgram;
}  // namespace agl

namespace gsys {

/// The lights of a bake light file, as they are loaded
struct BakeLightLists {
    struct Point {
        f32 position[3] = {};
        f32 color[3] = {};
        f32 radius = 0.0f;
    };
    struct Spot {
        f32 position[3] = {};
        f32 direction[3] = {};   // +0x0c
        f32 color[3] = {};       // +0x18
        f32 innerAngle = 0.0f;   // +0x24: in degrees
        f32 edgeAngle = 0.0f;    // +0x28: what the outer one is wider
        f32 reserved2c = 0.0f;
        f32 radius = 0.0f;       // +0x30
    };
    struct Area {
        f32 position[3] = {};
        f32 normal[3] = {};      // +0x0c
        f32 tangent[3] = {};     // +0x18
        f32 color[3] = {};       // +0x24
        f32 width = 0.0f;        // +0x30
        f32 height = 0.0f;
        f32 spread = 0.0f;       // +0x38: 0..1, of 90 degrees
    };
    template <typename T>
    struct List {
        s32 count = 0;
        u32 reserved04 = 0;
        const T* pItems = nullptr;
    };

    u8 reserved00[0x20] = {};
    List<Point> points;   // +0x20
    List<Spot> spots;     // +0x30
    List<Area> areas;     // +0x40
};
static_assert(sizeof(BakeLightLists::Point) == 0x1c);
static_assert(sizeof(BakeLightLists::Spot) == 0x34);
static_assert(sizeof(BakeLightLists::Area) == 0x3c);
static_assert(NN_OFFSETOF(BakeLightLists, points) == 0x20);
static_assert(NN_OFFSETOF(BakeLightLists, areas) == 0x40);

/// The sizes and the strength. A value that is not its own is the parent's
struct BakeLightParam {
    struct Link {
        void* pTarget = nullptr;
        u8 reserved08[4] = {};
        u32 id = 0;                    // +0x0c
    };

    u8 reserved00[0x10] = {};
    const void* pParent = nullptr;     // +0x10
    const Link* pLink = nullptr;       // +0x18
    u32 linkId = 0;                    // +0x20
    u8 reserved24[0x3c - 0x24] = {};
    f32 strength = 0.0f;               // +0x3c
    f32 mostRadius = 0.0f;             // +0x40
    f32 leastRadius = 0.0f;            // +0x44
    u8 strengthFlags = 0;              // +0x48: bit 0: its own (as the two below)
    u8 leastRadiusFlags = 0;
    u8 mostRadiusFlags = 0;

    f32 GetStrength() const { return Get(&BakeLightParam::strength, &BakeLightParam::strengthFlags); }
    f32 GetLeastRadius() const { return Get(&BakeLightParam::leastRadius, &BakeLightParam::leastRadiusFlags); }
    f32 GetMostRadius() const { return Get(&BakeLightParam::mostRadius, &BakeLightParam::mostRadiusFlags); }

private:
    f32 Get(f32 BakeLightParam::*pValue, u8 BakeLightParam::*pFlags) const;
    /// null: none
    const BakeLightParam* GetParent() const;
};
static_assert(NN_OFFSETOF(BakeLightParam, pParent) == 0x10);
static_assert(NN_OFFSETOF(BakeLightParam, linkId) == 0x20);
static_assert(NN_OFFSETOF(BakeLightParam, strength) == 0x3c);
static_assert(NN_OFFSETOF(BakeLightParam, leastRadius) == 0x44);
static_assert(NN_OFFSETOF(BakeLightParam, mostRadiusFlags) == 0x4a);

/// BakeLightDraw::flags
enum class BakeLightDrawFlag : u8 {
    None = 0,
    InScene = 1u << 0,
    InCubes = 1u << 1,
    Fades = 1u << 2,   // with the distance
    FadesNear = 1u << 3,
    FadesFar = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(BakeLightDrawFlag)

/// Draws the lights of the loaded bake light file as shapes
struct BakeLightDraw {
    static constexpr u8 Kind_Points = 1u << 0;
    static constexpr u8 Kind_Spots = 1u << 1;
    static constexpr u8 Kind_Areas = 1u << 2;
    struct Views {
        u8 reserved00[0x10] = {};
        u32 count = 0;
        u32 reserved14 = 0;
        agl::ViewCamera* pViews = nullptr;   // +0x18
    };
    /// Holds the settings the sizes and the strength come from (its class is not known)
    struct Settings {
        u8 reserved000[0x150] = {};
        const BakeLightParam* pParam = nullptr;
    };

    u8 reserved00[8] = {};
    const agl::ShaderProgram* pProgram = nullptr;   // +0x08
    u8 kinds = 0;                                   // +0x10: Kind_*
    BakeLightDrawFlag flags = BakeLightDrawFlag::None;  // +0x11
    u8 reserved12[2] = {};
    f32 nearBegin = 0.0f;                           // +0x14
    f32 nearEnd = 0.0f;
    f32 farBegin = 0.0f;                            // +0x1c
    f32 farEnd = 0.0f;
    u8 reserved24[4] = {};
    const Settings* pSettings = nullptr;            // +0x28

    /// isSameBrightness: every light's color is made as bright as any other's (bake_light_cube_draw)
    void Draw(agl::DrawHolder& holder, const Views& views, u32 viewIndex, f32 scale, bool isSameBrightness) const;
};
static_assert(NN_OFFSETOF(BakeLightDraw, kinds) == 0x10);
static_assert(NN_OFFSETOF(BakeLightDraw, nearBegin) == 0x14);
static_assert(NN_OFFSETOF(BakeLightDraw, pSettings) == 0x28);
static_assert(NN_OFFSETOF(BakeLightDraw::Views, pViews) == 0x18);

}  // namespace gsys
