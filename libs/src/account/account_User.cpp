#include "nn/account/account_User.h"

namespace nn::account {

namespace {

constexpr Uid kPlayer{0x0000000000000001, 0x5A3C9E1F0B7D2468};

}  // namespace

bool TryOpenPreselectedUser(UserHandle* pOut) {
    *pOut = {kPlayer, 1};
    return true;
}
u32 OpenUser(UserHandle* pOut, const Uid& uid) {
    *pOut = {uid, 1};
    return 0;
}
u32 GetUserId(Uid* pOut, const UserHandle&) {
    *pOut = kPlayer;
    return 0;
}
u32 GetNickname(Nickname* pOut, const Uid&) {
    *pOut = {"Player"};
    return 0;
}
u32 GetUserExistence(bool* pOut, const Uid& uid) {
    *pOut = uid == kPlayer;
    return 0;
}
u32 ListAllUsers(s32* pOutCount, Uid* pOut, s32 capacity) {
    *pOutCount = capacity > 0 ? 1 : 0;
    if (capacity > 0) *pOut = kPlayer;
    return 0;
}
u32 GetNetworkServiceAccountId(NetworkServiceAccountId* pOut, const UserHandle&) {
    constexpr u32 kNoAccount = 0x7C7C;   // (an error of the module, 124)
    *pOut = {};
    return kNoAccount;
}

}  // namespace nn::account
