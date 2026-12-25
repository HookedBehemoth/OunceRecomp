/* The SDK functions the game calls that the host answers with a constant, each with the reason that is enough (runtime/
   patch.h PATCH_ANSWER). An OS-facing import neither implemented (HLE) nor answered here stops the game when called,
   naming it (ounce/lift/src/gen.rs gen_stubs, libs/src/guest/guest_Stops.cpp hos_import_stop). Every answer below was seen called
   by a game, or belongs to a family one was seen calling (an audio effect's Add, Remove, Set and Is). Answers that
   leave a result unwritten (a float in s0, an output struct) are marked so: real HLEs if the game ever needs more. */
#include "hos.h"

/* ---- nn::account */
/* nn::account::LoadCachedNintendoAccountInfo(nn::account::CachedNintendoAccountInfo*, nn::account::UserHandle co... */
PATCH_ANSWER(_ZN2nn7account29LoadCachedNintendoAccountInfoEPNS0_25CachedNintendoAccountInfoERKNS0_10UserHandleEPvm, 0x7C7C,
             "an account error (module 124): no Nintendo Account is linked; the game reads the info only on success");

/* ---- nn::aoc */
/* nn::aoc::CountAddOnContent() */
PATCH_ANSWER(_ZN2nn3aoc17CountAddOnContentEv, 0,
             "0: no add-on content");
/* nn::aoc::ListAddOnContent(int*, int, int) */
PATCH_ANSWER(_ZN2nn3aoc16ListAddOnContentEPiii, 0,
             "0 listed, the list left as it was: no add-on content (CountAddOnContent answers 0)");

/* ---- nn::bcat */
/* nn::bcat::CancelSyncDeliveryCacheRequest() */
PATCH_ANSWER(_ZN2nn4bcat30CancelSyncDeliveryCacheRequestEv, 0,
             "nothing to do: no delivery is ever requested: the host has no network");
/* nn::bcat::Initialize() */
PATCH_ANSWER(_ZN2nn4bcat10InitializeEv, 0,
             "nothing to do: the delivery cache is never mounted");
/* nn::bcat::MountDeliveryCacheStorage() */
PATCH_ANSWER(_ZN2nn4bcat25MountDeliveryCacheStorageEv, 0x47a,
             "ResultNotFound (module 122, description 2): no delivery cache; the game retries only on TargetLocked (3)");
/* nn::bcat::UnmountDeliveryCacheStorage() */
PATCH_ANSWER(_ZN2nn4bcat27UnmountDeliveryCacheStorageEv, 0,
             "nothing to do: the delivery cache is never mounted");

/* ---- nn::friends (the friend list and play history, from the Nintendo Account's online services) */
/* nn::friends::Initialize() */
PATCH_ANSWER(_ZN2nn7friends10InitializeEv, 0,
             "nothing to do: every query answers that no network service account is linked");
/* nn::friends::SetAllocator(void* (*)(unsigned long), void (*)(void*, unsigned long)) */
PATCH_ANSWER(_ZN2nn7friends12SetAllocatorEPFPvmEPFvS1_mE, 0,
             "nothing to do: the host allocates nothing for the friends library");
/* nn::friends::CheckFriendListAvailability(bool*, nn::account::Uid const&) */
PATCH_ANSWER(_ZN2nn7friends27CheckFriendListAvailabilityEPbRKNS_7account3UidE, 0x7C7C,
             "an account error (module 124), the flag left as it was: no network service account; the game reads the flag only on success");
/* nn::friends::GetPlayHistoryRegistrationKey(nn::friends::PlayHistoryRegistrationKey*, nn::account::Uid const&, bool) */
PATCH_ANSWER(_ZN2nn7friends29GetPlayHistoryRegistrationKeyEPNS0_26PlayHistoryRegistrationKeyERKNS_7account3UidEb, 0x7C7C,
             "an account error (module 124), the key left as it was: no network service account; the game keeps a key only on success");

/* ---- nn::movie */
/* nn::movie::Finalize() */
PATCH_ANSWER(_ZN2nn5movie8FinalizeEv, 0,
             "0: the SDK's movie library is not used (libs/src/codec/codec_VideoDecoder.cpp)");
/* nn::movie::Initialize() */
PATCH_ANSWER(_ZN2nn5movie10InitializeEv, 0,
             "0 (success): the SDK's movie library is not used (libs/src/codec/codec_VideoDecoder.cpp plays the movies)");
/* nn::movie::IsInitialized() */
PATCH_ANSWER(_ZN2nn5movie13IsInitializedEv, 0,
             "0 (false): the SDK's movie library is not used (libs/src/codec/codec_VideoDecoder.cpp)");

/* ---- nn::nfp */
/* nn::nfp::AttachAvailabilityChangeEvent(nn::os::SystemEventType*) */
PATCH_ANSWER(_ZN2nn3nfp29AttachAvailabilityChangeEventEPNS_2os15SystemEventTypeE, 0,
             "nothing to do: no amiibo reader, the event is never signalled");
/* nn::nfp::Initialize() */
PATCH_ANSWER(_ZN2nn3nfp10InitializeEv, 0,
             "nothing to do: no amiibo reader");

/* ---- nn::nifm */
/* nn::nifm::GetCurrentProxySetting(nn::nifm::ProxySetting*) */
PATCH_ANSWER(_ZN2nn4nifm22GetCurrentProxySettingEPNS0_12ProxySettingE, 0,
             "0 (success), the setting left as it was: the host has no network");
/* nn::nifm::Initialize() */
PATCH_ANSWER(_ZN2nn4nifm10InitializeEv, 0,
             "0 (success): the host has no network");
/* nn::nifm::IsNetworkAvailable() */
PATCH_ANSWER(_ZN2nn4nifm18IsNetworkAvailableEv, 0,
             "0 (false): the host has no network");
/* nn::nifm::SubmitNetworkRequestAndWait() */
PATCH_ANSWER(_ZN2nn4nifm27SubmitNetworkRequestAndWaitEv, 0,
             "nothing to do: the request fails (IsNetworkAvailable answers false)");

/* ---- nn::prepo */
/* nn::prepo::AddInternetConnectionStatus(nn::prepo::PlayReport*, char const*, char const*, char const*) */
PATCH_ANSWER(_ZN2nn5prepo27AddInternetConnectionStatusEPNS0_10PlayReportEPKcS4_S4_, 0,
             "0 (success): play reports are never sent");
/* nn::prepo::GetOverSaveFrequencyLimitEvent() */
PATCH_ANSWER(_ZN2nn5prepo30GetOverSaveFrequencyLimitEventEv, 0,
             "0 (no event): play reports are never sent");
/* nn::prepo::RequestImmediateTransmission() */
PATCH_ANSWER(_ZN2nn5prepo28RequestImmediateTransmissionEv, 0,
             "0 (success): play reports are never sent");

/* ---- nn::ro */
/* nn::ro::ProtectRelro(void const*, void const*, void const*, void const*, void const*) */
PATCH_ANSWER(_ZN2nn2ro12ProtectRelroEPKvS2_S2_S2_S2_, 0,
             "0 (success): the host keeps the image writable; nothing to protect");

/* ---- nn::socket */
/* nn::socket::Close(int) */
PATCH_ANSWER(_ZN2nn6socket5CloseEi, 0,
             "0 (success): nothing was opened");
/* nn::socket::EventFd(unsigned long, nn::socket::EventFdFlags) */
PATCH_ANSWER(_ZN2nn6socket7EventFdEmNS0_12EventFdFlagsE, 0,
             "fd 0: only closed (EventFdRead / EventFdWrite stop the game if called)");
/* nn::socket::Initialize(nn::socket::Config const&) */
PATCH_ANSWER(_ZN2nn6socket10InitializeERKNS0_6ConfigE, 0,
             "0 (success): no network; the game then makes only event fds (EventFd, Close)");
/* nn::socket::IsInitialized() */
PATCH_ANSWER(_ZN2nn6socket13IsInitializedEv, 0,
             "0 (false): asked before Initialize, which is answered");

/* ---- nn::ssl */
/* nn::ssl::Initialize() */
PATCH_ANSWER(_ZN2nn3ssl10InitializeEv, 0,
             "0 (success): the host has no network");

/* ---- nn::streamplay (GameShare: the console streams the game to other consoles) */
/* nn::streamplay::GetRequiredMemorySize(nn::streamplay::StreamPlayType, nn::streamplay::StreamingMode, int) */
PATCH_ANSWER(_ZN2nn10streamplay21GetRequiredMemorySizeENS0_14StreamPlayTypeENS0_13StreamingModeEi, 0x1000,
             "a page: the game reserves the larger of two sizes at boot; the host never streams, so it stays unused");

/* ---- nn::swkbd (the software keyboard applet) */
/* nn::swkbd::GetRequiredWorkBufferSize(bool) */
PATCH_ANSWER(_ZN2nn5swkbd25GetRequiredWorkBufferSizeEb, 0xD000,
             "the SDK's work buffer size: the game allocates it at boot; the keyboard is shown only when a name is typed");
/* nn::swkbd::GetRequiredStringBufferSize() */
PATCH_ANSWER(_ZN2nn5swkbd27GetRequiredStringBufferSizeEv, 0x7D4,
             "the SDK's string buffer size (500 UTF-16 characters and a header): an allocation size only");
/* nn::swkbd::GetRequiredTextCheckWorkBufferSize() */
PATCH_ANSWER(_ZN2nn5swkbd34GetRequiredTextCheckWorkBufferSizeEv, 0x7D4,
             "the SDK's text check buffer size: an allocation size only");
