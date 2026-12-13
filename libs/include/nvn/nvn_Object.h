#pragma once

#include <stdint.h>

// NVN's objects as storage of their sizes (renderer/api/nvn_api.h's): what nn::gfx's backend makes and uses through the
// procs (nvn_ProcList.h). Their insides are NVN's. Read as C and as C++

#ifdef __cplusplus
#define NVN_OBJECT_ALIGN alignas(8)
#else
#define NVN_OBJECT_ALIGN _Alignas(8)
#endif

/* the NVN device (the game makes it; only pointed to) */
typedef struct NvnDeviceObject NvnDeviceObject;

typedef struct NvnQueueObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x2000];
} NvnQueueObject;
typedef struct NvnQueueBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnQueueBuilderObject;
typedef struct NvnCommandBufferObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0xa0];
} NvnCommandBufferObject;
typedef struct NvnSyncObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnSyncObject;
typedef struct NvnMemoryPoolObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x100];
} NvnMemoryPoolObject;
typedef struct NvnMemoryPoolBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnMemoryPoolBuilderObject;
typedef struct NvnBufferObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x30];
} NvnBufferObject;
typedef struct NvnBufferBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnBufferBuilderObject;
typedef struct NvnEventObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnEventObject;
typedef struct NvnEventBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x20];
} NvnEventBuilderObject;
typedef struct NvnTexturePoolObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x20];
} NvnTexturePoolObject;
typedef struct NvnSamplerPoolObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x20];
} NvnSamplerPoolObject;
typedef struct NvnDeviceBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x40];
} NvnDeviceBuilderObject;
typedef struct NvnTextureBuilderObject {
    NVN_OBJECT_ALIGN uint8_t reserved[0x80];
} NvnTextureBuilderObject;

#ifdef __cplusplus
static_assert(sizeof(NvnTextureBuilderObject) == 0x80, "an NVNtextureBuilder");
static_assert(sizeof(NvnDeviceBuilderObject) == 0x40, "an NVNdeviceBuilder");
#else
_Static_assert(sizeof(NvnTextureBuilderObject) == 0x80, "an NVNtextureBuilder");
_Static_assert(sizeof(NvnDeviceBuilderObject) == 0x40, "an NVNdeviceBuilder");
#endif

#undef NVN_OBJECT_ALIGN
