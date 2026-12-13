#pragma once

#include <stdint.h>

// NVN's objects as storage of their sizes (renderer/api/nvn_api.h's, here once): what nn::gfx's backend makes and uses
// through the procs (nvn_ProcList.h). Their insides are NVN's. Read as C and as C++; callers outside gfx name them
// through nn/gfx/gfx_NvnObject.h

#ifdef __cplusplus
#define NVN_OBJECT_ALIGN(size) alignas((size) < 8 ? (size) : 8)
#define NVN_OBJECT_SIZE(name, size) static_assert(sizeof(name) == (size), #name)
#define NVN_ZERO = 0
#else
#define NVN_OBJECT_ALIGN(size) _Alignas((size) < 8 ? (size) : 8)
#define NVN_OBJECT_SIZE(name, size) _Static_assert(sizeof(name) == (size), #name)
#define NVN_ZERO
#endif

/* the NVN device (the game makes it; only pointed to) */
typedef struct NvnDeviceObject NvnDeviceObject;

typedef struct NvnQueueObject {
    NVN_OBJECT_ALIGN(0x2000) uint8_t reserved[0x2000];
} NvnQueueObject;
NVN_OBJECT_SIZE(NvnQueueObject, 0x2000);
typedef struct NvnQueueBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnQueueBuilderObject;
NVN_OBJECT_SIZE(NvnQueueBuilderObject, 0x40);
typedef struct NvnCommandBufferObject {
    NVN_OBJECT_ALIGN(0xa0) uint8_t reserved[0xa0];
} NvnCommandBufferObject;
NVN_OBJECT_SIZE(NvnCommandBufferObject, 0xa0);
typedef struct NvnWindowObject {
    NVN_OBJECT_ALIGN(0x180) uint8_t reserved[0x180];
} NvnWindowObject;
NVN_OBJECT_SIZE(NvnWindowObject, 0x180);
typedef struct NvnWindowBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnWindowBuilderObject;
NVN_OBJECT_SIZE(NvnWindowBuilderObject, 0x40);
typedef struct NvnTextureObject {
    NVN_OBJECT_ALIGN(0x80) uint8_t reserved[0x80];
} NvnTextureObject;
NVN_OBJECT_SIZE(NvnTextureObject, 0x80);
typedef struct NvnDeviceBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnDeviceBuilderObject;
NVN_OBJECT_SIZE(NvnDeviceBuilderObject, 0x40);
typedef struct NvnTextureBuilderObject {
    NVN_OBJECT_ALIGN(0x80) uint8_t reserved[0x80];
} NvnTextureBuilderObject;
NVN_OBJECT_SIZE(NvnTextureBuilderObject, 0x80);
typedef struct NvnTextureViewObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x10];   /* (4-aligned: the game's code keeps a view in words on its stack) */
} NvnTextureViewObject;
NVN_OBJECT_SIZE(NvnTextureViewObject, 0x10);
typedef struct NvnTexturePoolObject {
    NVN_OBJECT_ALIGN(0x20) uint8_t reserved[0x20];
} NvnTexturePoolObject;
NVN_OBJECT_SIZE(NvnTexturePoolObject, 0x20);
typedef struct NvnSamplerObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];   /* (the game's objects keep 0x40 bytes for it: nn::gfx's sampler, agl's) */
} NvnSamplerObject;
NVN_OBJECT_SIZE(NvnSamplerObject, 0x40);
typedef struct NvnSamplerBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];   /* (the game's sampler set-up gives it 0x40 bytes, gfx_sampler_initialize) */
} NvnSamplerBuilderObject;
NVN_OBJECT_SIZE(NvnSamplerBuilderObject, 0x40);
typedef struct NvnSamplerPoolObject {
    NVN_OBJECT_ALIGN(0x20) uint8_t reserved[0x20];
} NvnSamplerPoolObject;
NVN_OBJECT_SIZE(NvnSamplerPoolObject, 0x20);
typedef struct NvnMemoryPoolObject {
    NVN_OBJECT_ALIGN(0x100) uint8_t reserved[0x100];
} NvnMemoryPoolObject;
NVN_OBJECT_SIZE(NvnMemoryPoolObject, 0x100);
typedef struct NvnMemoryPoolBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnMemoryPoolBuilderObject;
NVN_OBJECT_SIZE(NvnMemoryPoolBuilderObject, 0x40);
typedef struct NvnBufferObject {
    NVN_OBJECT_ALIGN(0x30) uint8_t reserved[0x30];
} NvnBufferObject;
NVN_OBJECT_SIZE(NvnBufferObject, 0x30);
typedef struct NvnBufferBuilderObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnBufferBuilderObject;
NVN_OBJECT_SIZE(NvnBufferBuilderObject, 0x40);
/* (0xa0: agl's and the NDSR library's programs keep their own fields right after it; nn::gfx's shader gives it 0xc0) */
typedef struct NvnProgramObject {
    NVN_OBJECT_ALIGN(0xa0) uint8_t reserved[0xa0];
} NvnProgramObject;
NVN_OBJECT_SIZE(NvnProgramObject, 0xa0);
/* NVN2's program builder: the device and the stages' shader data, taken at nvnProgramInitializeFromBuilder (the
   game's builders are 0x80 bytes) */
typedef struct NvnProgramBuilderObject {
    NVN_OBJECT_ALIGN(0x80) uint8_t reserved[0x80];
} NvnProgramBuilderObject;
NVN_OBJECT_SIZE(NvnProgramBuilderObject, 0x80);
typedef struct NvnSyncObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnSyncObject;
NVN_OBJECT_SIZE(NvnSyncObject, 0x40);
typedef struct NvnEventObject {
    NVN_OBJECT_ALIGN(0x40) uint8_t reserved[0x40];
} NvnEventObject;
NVN_OBJECT_SIZE(NvnEventObject, 0x40);
typedef struct NvnEventBuilderObject {
    NVN_OBJECT_ALIGN(0x20) uint8_t reserved[0x20];
} NvnEventBuilderObject;
NVN_OBJECT_SIZE(NvnEventBuilderObject, 0x20);
typedef struct NvnBlendStateObject {
    NVN_OBJECT_ALIGN(0x8) uint8_t reserved[0x8];
} NvnBlendStateObject;
NVN_OBJECT_SIZE(NvnBlendStateObject, 0x8);
typedef struct NvnColorStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x4];
} NvnColorStateObject;
NVN_OBJECT_SIZE(NvnColorStateObject, 0x4);
typedef struct NvnChannelMaskStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x4];
} NvnChannelMaskStateObject;
NVN_OBJECT_SIZE(NvnChannelMaskStateObject, 0x4);
typedef struct NvnDepthStencilStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x8];   /* (4-aligned: nn::gfx::DepthStencilState is 0x1c bytes) */
} NvnDepthStencilStateObject;
NVN_OBJECT_SIZE(NvnDepthStencilStateObject, 0x8);
typedef struct NvnMultisampleStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x18];   /* (4-aligned: nn::gfx::RasterizerState keeps it at +4) */
} NvnMultisampleStateObject;
NVN_OBJECT_SIZE(NvnMultisampleStateObject, 0x18);
typedef struct NvnPolygonStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x4];
} NvnPolygonStateObject;
NVN_OBJECT_SIZE(NvnPolygonStateObject, 0x4);
typedef struct NvnVertexAttribStateObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x4];
} NvnVertexAttribStateObject;
NVN_OBJECT_SIZE(NvnVertexAttribStateObject, 0x4);
typedef struct NvnVertexStreamStateObject {
    NVN_OBJECT_ALIGN(0x8) uint8_t reserved[0x8];
} NvnVertexStreamStateObject;
NVN_OBJECT_SIZE(NvnVertexStreamStateObject, 0x8);
typedef struct NvnPackagedTextureLayoutObject {
    NVN_OBJECT_ALIGN(0x4) uint8_t reserved[0x8];   /* (4-aligned: nn::gfx's texture info keeps it at +0x24) */
} NvnPackagedTextureLayoutObject;
NVN_OBJECT_SIZE(NvnPackagedTextureLayoutObject, 0x8);

/* NVNcopyRegion: a box of texels (nn::gfx::CopyRegion; zero unless given, in C++) */
typedef struct NvnCopyRegion {
    int32_t xoffset NVN_ZERO;
    int32_t yoffset NVN_ZERO;
    int32_t zoffset NVN_ZERO;
    int32_t width NVN_ZERO;
    int32_t height NVN_ZERO;
    int32_t depth NVN_ZERO;
} NvnCopyRegion;
NVN_OBJECT_SIZE(NvnCopyRegion, 0x18);

/* NVNshaderData: a stage's code (its GPU address) and its control section */
typedef struct NvnShaderData {
    uint64_t data;
    const void* pControl;
} NvnShaderData;
NVN_OBJECT_SIZE(NvnShaderData, 0x10);

/* The page of a memory pool's storage: its size's multiple and its alignment (NVN_DEVICE_INFO_MEMORY_POOL_PAGE_SIZE) */
#define NVN_MEMORY_POOL_PAGE_SIZE 0x1000

#undef NVN_ZERO
#undef NVN_OBJECT_SIZE
#undef NVN_OBJECT_ALIGN
