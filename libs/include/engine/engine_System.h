#pragma once

#include "nn/types.h"

// What the operating system, the player's settings and the renderer give: the program that runs the translated code
// defines these

namespace engine {

f32 FixedRenderScale();   // the player's setting, 0: the game still chooses
void DynamicResolutionRan();
u64 PictureSize();   // the settings' picture: the width, and the height above it
u32 DisplayRefreshWanted(void* pSettings);   // the mode counts as changed (and what the HUD needs is done)
u64 WindowFrameSize();   // the same of the frame that follows the window, 0: it does not
f32 SunShadowScale();   // the player's setting
u32 IsChecking();   // 1: the pass is called in the game, which compares it with the one here
void LockMutex(void* pMutex);
void UnlockMutex(void* pMutex);
u32 TryLockMutex(void* pMutex);
void InitializeMutex(void* pMutex, u32 recursive, s32 lockLevel);
void FinalizeMutex(void* pMutex);
void WaitEvent(void* pEvent);
void SignalEvent(void* pEvent);
void WaitSystemEvent(void* pEvent);
void YieldThread();
u64 AtomicMonitor(const void* pValue);   // a wait's state, read before the value
void AtomicWait(const void* pValue, u64 monitor);
void AtomicNotifyAll(const void* pValue);
u32 WorkerIndex();
u64 SystemTick();
void*ThreadValue(u32 slot);   // what the calling thread keeps in the slot
u32 WholeFrames(const void* pCounter, f32 frames);   // whole ones; a counter keeps what is left over
void NameLayerList();
void NameComputeList();
void NameGateList();
void NameHeadList();
void AdjustViewport(s32* pX, s32* pY, u32* pWidth, u32* pHeight);
u32 IsMutexHeld(void* pMutex);   // by the calling thread
u32 ParkFrames();   // the settings of the transient textures' places
u32 ParkFill();   // in percent
u64 TransientRangeSize(u64 poolSize);
u64 VirtualPoolRange(const void* pNvnPool, u64* pSize);   // its GPU address, 0: not a virtual pool
u32 TransientPool(u64 begin, u64 end);   // the renderer's (vk_list_api.h); 0: not made
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment);
void TransientSlot(u64 address, u64 size);   // size 0: no slot any more
void TransientOutside(const char* pName, u32 width, u32 height, u64 size);
void TargetGiven(const void* pNvnTexture, u64 address);   // nothing when the texture is elsewhere
void*DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags);
u32 LocalShadowRounding();   // 0: the maps' own sizes, 1: the size classes, more: multiples of it
f32 LocalShadowScale();   // the player's setting
void CountStep(s32 step);
void CheckShape(const char* pName);
void NameJobList(const void* pKeyRecord);
void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass);
u32 IsCheckRepeat();   // 1: a check runs this code the second time: what it tells the game's objects was told already
u32 TakeKeptAnswer(const void* pCode, const void* pObject, u64* pAnswer);   // 1: the answer that a check kept
void Fatal(const char* pMessage);

}  // namespace engine
