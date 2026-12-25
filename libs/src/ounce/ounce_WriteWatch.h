#pragma once

namespace ounce {

/// debug.watch=<expr>[:<bytes>],... (GuestItem's): each write of the program's that changes those bytes, logged with its
/// writer. At each present: every expression is evaluated again, since the object may come later or be made anew elsewhere
void UpdateWriteWatch();

}  // namespace ounce
