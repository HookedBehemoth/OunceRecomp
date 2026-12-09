#pragma once
// What libs asks of the game, and what it does in the game's place, declared as C++: an ordinary declaration with one
// of these annotations, in a header. ounce tool boundary (ounce/builder/src/boundary.rs) reads them with clang and
// writes their code into the module's build (hrhost), its registers and stack words placed by AAPCS64 from the declared
// types. The lift checks each against the game's function (docs/boundary.md)
//
//     GUEST_CALL(color_copy_first_draw) void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);
//     GUEST_REPLACE(ndsr_layer_draw) void Draw(agl::DrawHolder& holder, const Target& target);
//     GUEST_HOOK(terrain_view_block_write) engine::PatchResult WriteViewBlock(void* pScene, u32 view, u32 allCopies);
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

namespace engine {
/// what a GUEST_HOOK did
enum class PatchResult { Replace, Continue };
/// a GUEST_HOOK's result, when it replaces a game function that returns one: value is what the caller gets
template <typename T>
struct HookResult {
    T value{};
};
}  // namespace engine
