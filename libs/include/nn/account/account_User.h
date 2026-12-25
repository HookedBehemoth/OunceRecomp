#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The console's users: one, "Player", who is signed in from the start and has no Nintendo Account
namespace nn::account {

struct Uid {
    u64 low, high;

    bool operator==(const Uid&) const = default;
};
/// A user who is open
struct UserHandle {
    Uid uid;
    u64 context;
};
struct Nickname {
    char text[33];   ///< UTF-8
};
struct AsyncContext;
struct CachedNintendoAccountInfo;
struct NetworkServiceAccountId {
    u64 value;
};

GUEST_ANSWER_SDK(0, "nothing to do: the user is always there") void Initialize();
GUEST_REPLACE_SDK() bool TryOpenPreselectedUser(UserHandle* pOut);
GUEST_REPLACE_SDK() u32 OpenUser(UserHandle* pOut, const Uid& uid);
GUEST_ANSWER_SDK(0, "nothing to do: the handle holds nothing") void CloseUser(const UserHandle& handle);
GUEST_REPLACE_SDK() u32 GetUserId(Uid* pOut, const UserHandle& handle);
GUEST_REPLACE_SDK() u32 GetNickname(Nickname* pOut, const Uid& uid);
GUEST_REPLACE_SDK() u32 GetUserExistence(bool* pOut, const Uid& uid);
GUEST_REPLACE_SDK() u32 ListAllUsers(s32* pOutCount, Uid* pOut, s32 capacity);

// No Nintendo Account, so nothing online: an error of the module (124). The game looks at what they give only on success
/// (0 would say that the task began, and the game would wait for *pContext, which nothing has set up)
GUEST_ANSWER_SDK(0x2307C, "error 280 of the module: no network service account") u32 EnsureNetworkServiceAccountIdTokenCacheAsync(AsyncContext* pContext, const UserHandle& handle);
GUEST_ANSWER_SDK(0x7C7C, "an error of the module: no network service account") u32 EnsureNetworkServiceAccountAvailable(const UserHandle& handle);
GUEST_REPLACE_SDK() u32 GetNetworkServiceAccountId(NetworkServiceAccountId* pOut, const UserHandle& handle);
GUEST_ANSWER_SDK(0x7C7C, "an error of the module: no Nintendo Account is linked", _ZN2nn7account29LoadCachedNintendoAccountInfoEPNS0_25CachedNintendoAccountInfoERKNS0_10UserHandleEPvm)
u32 LoadCachedNintendoAccountInfo(CachedNintendoAccountInfo* pOut, const UserHandle& handle, u8* pWorkBuffer, u64 size);

}  // namespace nn::account
