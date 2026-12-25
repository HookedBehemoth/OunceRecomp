#pragma once

#include "engine/engine_Boundary.h"
#include "nn/account/account_User.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

// The services of the console that the PC has not: no network and nothing that needs one, no reader for amiibo, no other console to
// play with. What the game asks of each, and why the answer is enough

namespace nn {
struct Result {
    u32 value;
};

/// Add-on content
namespace aoc {
GUEST_ANSWER_SDK(0, "there is none") s32 CountAddOnContent();
GUEST_ANSWER_SDK(0, "none listed (CountAddOnContent)") s32 ListAddOnContent(s32* pOut, s32 offset, s32 count);
}  // namespace aoc

/// Data that Nintendo sends to the game
namespace bcat {
GUEST_ANSWER_SDK(0, "nothing to do: it is never mounted") void Initialize();
GUEST_ANSWER_SDK(0x47A, "ResultNotFound (module 122, 2): the game tries again only on TargetLocked (3)") u32 MountDeliveryCacheStorage();
GUEST_ANSWER_SDK(0, "nothing to do: it is never mounted") void UnmountDeliveryCacheStorage();
GUEST_ANSWER_SDK(0, "nothing to do: it is never asked for") void CancelSyncDeliveryCacheRequest();
}  // namespace bcat

namespace err {
/// To the log
GUEST_REPLACE_SDK() void ShowError(Result result);
}  // namespace err

/// The friend list and the play history
namespace friends {
struct PlayHistoryRegistrationKey;
GUEST_ANSWER_SDK(0, "nothing to do: each query is refused") void Initialize();
GUEST_ANSWER_SDK(0, "nothing to do: the host allocates nothing for it", _ZN2nn7friends12SetAllocatorEPFPvmEPFvS1_mE) void SetAllocator(engine::GuestCode allocate, engine::GuestCode free);
GUEST_ANSWER_SDK(0x7C7C, "an error of the account module: the game reads the flag only on success") u32 CheckFriendListAvailability(bool* pOut, const account::Uid& uid);
GUEST_ANSWER_SDK(0x7C7C, "an error of the account module: the game keeps a key only on success")
u32 GetPlayHistoryRegistrationKey(PlayHistoryRegistrationKey* pOut, const account::Uid& uid, bool isLocal);
}  // namespace friends

/// The SDK's movies: libs/src/codec plays the game's
namespace movie {
GUEST_ANSWER_SDK(0, "0 (success): not used") u32 Initialize();
GUEST_ANSWER_SDK(0, "0 (success): not used") u32 Finalize();
GUEST_ANSWER_SDK(0, "false: not used") bool IsInitialized();
}  // namespace movie

/// amiibo
namespace nfp {
GUEST_ANSWER_SDK(0, "nothing to do: there is no reader") void Initialize();
/// An event that is never set
GUEST_REPLACE_SDK() void AttachAvailabilityChangeEvent(os::SystemEventType* pEvent);
}  // namespace nfp

/// The network
namespace nifm {
struct ProxySetting;
GUEST_ANSWER_SDK(0, "0 (success)") u32 Initialize();
GUEST_ANSWER_SDK(0, "false: there is none") bool IsNetworkAvailable();
GUEST_ANSWER_SDK(0, "nothing to do: the request fails (IsNetworkAvailable)") void SubmitNetworkRequestAndWait();
GUEST_ANSWER_SDK(0, "0 (success), the setting as it was: nothing connects by it") u32 GetCurrentProxySetting(ProxySetting* pOut);
}  // namespace nifm

/// Which of Nintendo's servers a console asks
namespace nsd {
struct EnvironmentIdentifier {
    char text[8];
};
/// "lp1", as a sold console: the game looks for "t-" at the start, a test one
GUEST_REPLACE_SDK() void GetEnvironmentIdentifier(EnvironmentIdentifier* pOut);
}  // namespace nsd

/// The console's fonts: there are none here, so empty ones that are loaded
namespace pl {
enum class SharedFontType : int;
GUEST_ANSWER_SDK(1, "loaded") s32 GetSharedFontLoadState(SharedFontType type);
GUEST_REPLACE_SDK(_ZN2nn2pl20GetSharedFontAddressENS0_14SharedFontTypeE) const u8* GetSharedFontAddress(SharedFontType type);
GUEST_ANSWER_SDK(0, "empty") u64 GetSharedFontSize(SharedFontType type);
}  // namespace pl

/// Reports to Nintendo of how the game is played: the SDK's own code makes them, and none is sent
namespace prepo {
class PlayReport {
public:
    GUEST_ANSWER_SDK(0, "0 (success): dropped") u32 Save();
    GUEST_ANSWER_SDK(0, "0 (success): dropped") u32 Save(const account::Uid& uid);
    GUEST_ANSWER_SDK(0, "0 (success): dropped") u32 Send(const account::Uid& uid);
};
/// A sending, which is over at once
class AsyncContext {
public:
    GUEST_ANSWER_SDK(0, "nothing to undo", _ZN2nn5prepo12AsyncContextD1Ev) void Destruct();
    /// *pOut is made, and set
    GUEST_REPLACE_SDK() u32 GetCompletionEvent(os::SystemEvent* pOut);
    GUEST_ANSWER_SDK(0, "0 (success)") u32 GetResult();
};
GUEST_ANSWER_SDK(0, "0 (success): dropped") u32 AddInternetConnectionStatus(PlayReport* pReport, const char* pKey, const char* pSecond, const char* pThird);
GUEST_ANSWER_SDK(0, "no event: nothing is saved too often") os::SystemEvent* GetOverSaveFrequencyLimitEvent();
GUEST_ANSWER_SDK(0, "0 (success): dropped") u32 RequestImmediateTransmission();
}  // namespace prepo

/// Modules that are loaded while the game runs
namespace ro {
GUEST_ANSWER_SDK(0, "0 (success): the host keeps the image writable", _ZN2nn2ro12ProtectRelroEPKvS2_S2_S2_S2_)
u32 ProtectRelro(const u8* pFirst, const u8* pSecond, const u8* pThird, const u8* pFourth, const u8* pFifth);
}  // namespace ro

namespace socket {
struct Config;
enum class EventFdFlags : int;
GUEST_ANSWER_SDK(0, "0 (success): the game then makes event files only (EventFd, Close)") u32 Initialize(const Config& config);
GUEST_ANSWER_SDK(0, "false: asked before Initialize, which is answered") bool IsInitialized();
GUEST_ANSWER_SDK(0, "file 0, which is only closed: a read or a write of one stops the game") int EventFd(u64 value, EventFdFlags flags);
GUEST_ANSWER_SDK(0, "0 (success): nothing was opened") int Close(int file);
namespace detail {
struct PollEntry {
    int file;
    s16 events, foundEvents;
};
/// Nothing is ever ready: 0 after the timeout, which the game's own network thread waits in; after 50 ms at most, which it takes as
/// a wake without a reason
GUEST_REPLACE_SDK(_ZN2nn6socket6detail4PollEP6pollfdmi) int Poll(PollEntry* pFiles, u64 count, int timeoutMs);
GUEST_REPLACE_SDK(_ZN2nn6socket6detail4PollEPNS0_6PollFdEmi) int PollFiles(PollEntry* pFiles, u64 count, int timeoutMs);
}  // namespace detail
}  // namespace socket

namespace ssl {
GUEST_ANSWER_SDK(0, "0 (success): there is no network") u32 Initialize();
}  // namespace ssl

/// GameShare: the game shown on other consoles
namespace streamplay {
enum class StreamPlayType : int;
enum class StreamingMode : int;
GUEST_ANSWER_SDK(0x1000, "a page: the game sets the larger of two sizes aside, and never uses it") u64 GetRequiredMemorySize(StreamPlayType type, StreamingMode mode, s32 count);
}  // namespace streamplay

/// The console's keyboard, shown when a name is typed: the sizes are the SDK's, which the game allocates at its start
namespace swkbd {
GUEST_ANSWER_SDK(0xD000, "the SDK's size") u64 GetRequiredWorkBufferSize(bool isLarge);
GUEST_ANSWER_SDK(0x7D4, "the SDK's size: 500 UTF-16 characters and a head") u64 GetRequiredStringBufferSize();
GUEST_ANSWER_SDK(0x7D4, "the SDK's size") u64 GetRequiredTextCheckWorkBufferSize();
}  // namespace swkbd

}  // namespace nn
