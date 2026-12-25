#pragma once
// What libs asks of the game, and what it does in the game's place, declared as C++: an ordinary declaration with one
// of these annotations, in a header. ounce tool boundary (ounce/builder/src/boundary.rs) reads them with clang and
// writes their code into hrhost's build, its registers and stack words placed by AAPCS64 from the declared
// types. The lift checks each against the game's function (docs/boundary.md)
//
//     GUEST_CALL(color_copy_first_draw) void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);
//     GUEST_REPLACE(ndsr_layer_draw) void Draw(agl::DrawHolder& holder, const Target& target);
//     GUEST_HOOK(terrain_view_block_write) engine::PatchResult WriteViewBlock(void* pScene, u32 view, u32 allCopies);
//     GUEST_WRAP(movie_module_play) bool Play(const char* pPath, Ndve* pNdve, engine::Original<bool(Module*, const char*, Ndve*)> original);
//     GUEST_REPLACE_SDK() void GetGraphicsMemoryInfo(MemoryInfo* pInfo);
//     GUEST_ANSWER_SDK(0, "no add-on content is installed") s32 CountAddOnContent();
//     GUEST_SVC(0x0C) u32 GetThreadPriority(engine::SvcOut<s32>& priority, Handle thread);
//     struct GUEST_CLASS(vt_skeleton) Skeleton { GUEST_VIRTUAL(0x30) s32 GetBoneCount() const; };
//
// The label is the game's function's in games/<game>/labels.txt, never its address. A member function passes its
// object first; a reference is passed as the address of what it names. The bodies of GUEST_CALL declarations and the
// entries of the patches are the boundary's, not libs'

/// a call of the game's function <label>: the boundary defines the declaration
#define GUEST_CALL(label) [[clang::annotate("hookshot.guest_call:" #label)]]
/// the game's function <label> replaced by this one (libs defines it): every call of the game's function is a call of
/// this, its arguments and its result where AAPCS64 puts them
#define GUEST_REPLACE(label) [[clang::annotate("hookshot.replace:" #label)]]
/// this function (libs defines it) runs before the game's function <label>, on the same arguments, and returns an
/// engine::PatchResult: Continue runs the game's function after it (the registers as the call left them), Replace returns
/// to the caller. When the game's function has a result, the hook's last parameter is an engine::HookResult<T>&: a
/// hook that replaces leaves the result in it
#define GUEST_HOOK(label) [[clang::annotate("hookshot.hook:" #label)]]
/// this function (libs defines it) runs in place of the game's function <label>, on the same arguments, and returns its
/// result; its last parameter, an engine::Original<R(Args...)>, runs the game's function (its body as the game has it)
/// on the arguments it is given, the object first for a member function, as often as the wrap asks: before, after, with
/// other arguments, or not at all
#define GUEST_WRAP(label) [[clang::annotate("hookshot.wrap:" #label)]]
/// the SDK's function of this very name and signature (its C++ symbol is this declaration's: nn::os::..., the namespaces,
/// the class and the parameters' types as the SDK spells them) replaced by this one, wherever the game or the SDK
/// calls it; the lift stops when the image has no such symbol. Options, in any order: a symbol, for a function whose
/// name or types are spelled another way here (_ZN2nn4time13ClockSnapshotC1Ev; a C function's name);
/// sdk(min) or sdk(min, max), the SDK majors that have the function; clobbers("why"), a call keeps no register
#define GUEST_REPLACE_SDK(...) [[clang::annotate("hookshot.sdk:" #__VA_ARGS__)]]
/// the SDK's function answered with a constant (x0), without a call of the host: value and why it is enough, then the
/// options of GUEST_REPLACE_SDK but clobbers. Declared only: its body is the boundary's, which returns the value
#define GUEST_ANSWER_SDK(...) [[clang::annotate("hookshot.answer:" #__VA_ARGS__)]]
/// the host's answer to the supervisor call `svc #number` (0x and two upper-case hex digits), declared as the console's
/// C function of the call: a parameter is read from the register of its place, an engine::SvcOut<T>& is a result, in
/// x1, x2, ... in their order (its own place is the wrapper's pointer, which the call does not look at), the result in
/// x0; an engine::SvcAddress, last, is the guest address of the svc. Every other register keeps its value
#define GUEST_SVC(number) [[clang::annotate("hookshot.svc:" #number)]]
/// the game class a libs class mirrors: the labels of its vtable (games/<game>/vtables.txt), one or more (struct
/// GUEST_CLASS(label) Name { ... }). The lift checks each GUEST_VIRTUAL of the class in these vtables and in the image's
/// vtables derived from them. GUEST_CLASS() of no label: a class whose vtable is not known; its GUEST_VIRTUALs are
/// called the same, unchecked (docs/boundary.md)
#define GUEST_CLASS(...) [[clang::annotate("hookshot.guest_class:" #__VA_ARGS__)]]
/// a virtual function of the game's class, at slot (the byte offset in its vtable): the boundary defines the member
/// function (a plain one, not C++ virtual) to call what the object's own vtable holds there
#define GUEST_VIRTUAL(slot) [[clang::annotate("hookshot.guest_virtual:" #slot)]]
/// the same, devirtualized as the game does it: when the slot holds the game's function <label> (the class's own), the
/// member function port (libs' port of it, the same signature) runs instead, else the slot's function
#define GUEST_VIRTUAL_DEFAULT(slot, label, port) [[clang::annotate("hookshot.guest_virtual:" #slot ":" #label ":" #port)]]
/// whether the object's slot holds the game's function <label> (bool Name() const): the class's own, which the game
/// compares the slot with. The lift checks that a vtable of the class holds it there
#define GUEST_VIRTUAL_IS(slot, label) [[clang::annotate("hookshot.guest_virtual_is:" #slot ":" #label)]]
/// a call through a code pointer that is no vtable slot (one the game registered, a field of its data): the function's
/// first parameter is the code (engine::GuestCode), the others its arguments, placed by AAPCS64. The labels are the
/// game functions known to be called this way: each is checked against the declaration (none: nothing checks it)
#define GUEST_CODE(...) [[clang::annotate("hookshot.guest_code:" #__VA_ARGS__)]]

#include <cstdint>

namespace engine {
/// a code pointer of the game's (a GUEST_CODE's target): its function, as the game's data holds it
enum class GuestCode : std::uint64_t {};
/// what a GUEST_HOOK did
enum class PatchResult { Replace, Continue };
/// a GUEST_HOOK's result, when it replaces a game function that returns one: value is what the caller gets
template <typename T>
struct HookResult {
    T value{};
};
/// a GUEST_SVC's result in a register after x0: value is what the guest gets
template <typename T>
struct SvcOut {
    T value{};
};
/// the guest address of the svc instruction a GUEST_SVC answers
enum class SvcAddress : std::uint64_t {};
/// a GUEST_WRAP's way to the game's function it wraps: original(args...) runs the game's body on these arguments (the
/// object first for a member function, as a pointer) and returns its result. The boundary makes it; libs only calls it
template <typename F>
class Original;
template <typename R, typename... Args>
class Original<R(Args...)> {
public:
    using Code = R (*)(Args...);
    explicit constexpr Original(Code code) : m_Code(code) {}
    R operator()(Args... args) const { return m_Code(static_cast<Args&&>(args)...); }

private:
    Code m_Code;
};
}  // namespace engine
