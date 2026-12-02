#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// Requests that other threads make for a view, and the view's camera that they are served with (the scene's +0xc40 holds
// three such sets; what is asked for is U)

namespace gsys {

struct ViewRequestNode {
    ViewRequestNode* pPrev = nullptr;   // +0x0
    ViewRequestNode* pNext = nullptr;   // +0x8

    bool IsLinked() const { return pPrev != nullptr || pNext != nullptr; }
    void Unlink();
};

struct ViewRequest {
    u8 reserved00[8] = {};
    u8 flags = 0;                       // +0x08
    u8 reserved09[0xf] = {};
    ViewRequestNode node;               // +0x18
    u32 state = 0;                      // +0x28: 0: done, it leaves the list
    u8 reserved2c[0xb] = {};
    u8 framesLeft = 0;                  // +0x37
};
static_assert(NN_OFFSETOF(ViewRequest, node) == 0x18);
static_assert(NN_OFFSETOF(ViewRequest, framesLeft) == 0x37);

struct ViewRequestSet {
    struct Camera {
        nn::util::MatrixRowMajor4x3f inverseView{};   // +0x00
        f32 nearZ = 0.0f;                             // +0x30
        f32 farZ = 0.0f;                              // +0x34
        f32 tanHalfFovy = 0.0f;                       // +0x38
        f32 aspect = 0.0f;                            // +0x3c
    };
    static_assert(sizeof(Camera) == 0x40);

    struct View {
        static constexpr u32 CameraCount = 2;

        Camera cameras[CameraCount];                  // +0x000
        u8 reserved080[0x90] = {};
        u32 newCount = 0;                             // +0x110
        u8 pad114[4] = {};
        ViewRequest** ppNew = nullptr;                // +0x118: a ring
        ViewRequestNode requests;                     // +0x120: the list's head
        s32 requestCount = 0;                         // +0x130
        s32 nodeOffset = 0;                           // +0x134: of a request's node
        s32 activeCount = 0;                          // +0x138
        s32 activeCapacity = 0;                       // +0x13c
        ViewRequest** ppActive = nullptr;             // +0x140
        u8 reserved148[4] = {};
        u32 newEnd = 0;                               // +0x14c: where the ring is written
        u32 newBegin = 0;                             // +0x150: where it is read
        u8 activeFlags = 0;                           // +0x154: of all active requests together
        u8 cameraIndex = 0;                           // +0x155: the camera that is written
        u8 reserved156[2] = {};

        ViewRequest* GetRequest(ViewRequestNode* pNode) const {
            return reinterpret_cast<ViewRequest*>(reinterpret_cast<u8*>(pNode) - nodeOffset);
        }
        ViewRequestNode* GetNode(ViewRequest* pRequest) const {
            return reinterpret_cast<ViewRequestNode*>(reinterpret_cast<u8*>(pRequest) + nodeOffset);
        }
        void TakeNewRequests(u32 ringSize);
        void UpdateActiveRequests();
    };
    static_assert(sizeof(View) == 0x158);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                                // +0x08
    u8 pad0c[4] = {};
    View* pViews = nullptr;                           // +0x10
    u8 reserved18[8] = {};
    u32 ringSize = 0;                                 // +0x20
    u8 pad24[4] = {};
    nn::os::MutexType mutex;                          // +0x28

    /// A view's camera, and its list of requests for the frame
    void UpdateView(const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection,
                    u32 viewIndex);
};
static_assert(NN_OFFSETOF(ViewRequestSet::View, newCount) == 0x110);
static_assert(NN_OFFSETOF(ViewRequestSet::View, requests) == 0x120);
static_assert(NN_OFFSETOF(ViewRequestSet::View, ppActive) == 0x140);
static_assert(NN_OFFSETOF(ViewRequestSet::View, activeFlags) == 0x154);
static_assert(NN_OFFSETOF(ViewRequestSet, mutex) == 0x28);

}  // namespace gsys
