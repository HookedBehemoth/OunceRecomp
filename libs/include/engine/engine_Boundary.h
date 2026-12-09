#pragma once
// What libs asks of the game, declared as C++: an ordinary declaration with one of these annotations, in a header.
// ounce tool boundary (ounce/builder/src/boundary.rs) reads them with clang and writes their bodies into the module's
// build (hrhost): each calls the game's lifted function as the game's own callers do, its registers and stack words
// placed by AAPCS64 from the declared types. The lift checks them against the function (docs/boundary.md)
//
//     GUEST_CALL(color_copy_first_draw) void DrawColorCopyFirst(void* pObject, agl::DrawHolder& holder, void* pView);
//
// The label is the game's function's in games/<game>/labels.txt, never its address. A member function passes its
// object first; a reference is passed as the address of what it names. The bodies are the boundary's, not libs'

/// a call of the game's function <label>
#define GUEST_CALL(label) [[clang::annotate("hookshot.guest_call:" #label)]]
