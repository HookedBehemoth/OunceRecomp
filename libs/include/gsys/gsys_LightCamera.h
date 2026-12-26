#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// The camera a shadow map is drawn from

namespace gsys {

/// The light camera (a sead look-at camera, of a class of the scene's): the view matrix is computed from eye, at and up by its virtual
/// update; the engine keeps the eye and the target a second time as doubles.
struct LightCamera {
    const void* pVtable = nullptr;           // +0x00: the camera class (the matrix update is its slot +0x20)
    nn::util::MatrixRowMajor4x3f view = {};  // +0x08: the view matrix
    nn::util::Float3 eye = {};               // +0x38
    nn::util::Float3 at = {};                // +0x44
    nn::util::Float3 up = {};                // +0x50
    u8 reserved5c[4] = {};                   // +0x5c
    nn::util::Double3 eyeD = {};             // +0x60: the eye as doubles
    nn::util::Double3 atD = {};              // +0x78: the target as doubles

    /// The view from the eye and the target (as doubles) and the up vector (the light's LookAt class; kept when the
    /// eye is the target).
    void UpdateMatrix();
};
static_assert(sizeof(LightCamera) == 0x90);
static_assert(NN_OFFSETOF(LightCamera, view) == 0x08);
static_assert(NN_OFFSETOF(LightCamera, eye) == 0x38);
static_assert(NN_OFFSETOF(LightCamera, at) == 0x44);
static_assert(NN_OFFSETOF(LightCamera, up) == 0x50);
static_assert(NN_OFFSETOF(LightCamera, eyeD) == 0x60);
static_assert(NN_OFFSETOF(LightCamera, atD) == 0x78);

}  // namespace gsys
