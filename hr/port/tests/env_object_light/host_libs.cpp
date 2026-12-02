// gsys::LocalShadowManager::CreateLight (gsys_LocalShadowLightCreate.cpp) and EnvObjectNameRef::Resolve
// (gsys_EnvObjectName.cpp) on the cases of emu.py, in place: the calls in order, every word and the result, exact. The
// engine's empty string is outside the arena: such a case has a one-byte buffer of its own here.
// Build and run: LIBS=1 hr/port/tests/run.sh env_object_light [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_LocalShadow.h"

using namespace arena;

void nn::os::LockMutex(MutexType* m) { next(2, {u(m)}); }
void nn::os::UnlockMutex(MutexType* m) { next(3, {u(m)}); }
namespace gsys {
s16 EnvObject::GetLocalShadowLightType() { return at<s16>(kData + 8); }
EnvObject* EnvObject::AsLocalShadowLight() { return reinterpret_cast<EnvObject*>(next(4, {u(this)})[1]); }
void LocalShadowLightSlot::Setup(const LocalShadowLightArg& arg) {
    const auto* w = reinterpret_cast<const uint64_t*>(&arg);
    flags = static_cast<u8>(next(1, {u(this), w[0], w[1], w[2], w[3]})[5]);
}
s32 EnvObjectNameRef::GetNameCount() const { return static_cast<s32>(next(5, {u(this)})[1]); }
const sead::SafeString& EnvObjectNameRef::GetName(s32 i) const {
    return *reinterpret_cast<const sead::SafeString*>(next(6, {u(this), static_cast<u32>(i)})[2]);
}
void EnvObjectNameRef::Listener::OnResolved(EnvObjectNameRef& ref) { next(7, {u(this), u(&ref), static_cast<u32>(ref.index)}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        static char empty[1];
        if (k.kind == 0) {
            const s32 index = at<gsys::LocalShadowManager>(k.a[0]).CreateLight(reinterpret_cast<const void*>(k.a[1]), static_cast<u32>(k.a[2]), static_cast<s32>(k.a[3]), reinterpret_cast<const void*>(k.a[4]));
            if (static_cast<u32>(index) != static_cast<u32>(k.result)) fail("result");
        } else {
            auto& name = at<uint64_t>(k.a[0] + 0x18);
            const uint64_t engine = name;
            if (!in(engine)) name = u(empty);
            at<gsys::EnvObjectNameRef>(k.a[0]).Resolve();
            name = engine;
        }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) fail("word");
    });
}
