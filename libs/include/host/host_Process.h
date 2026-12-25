#pragma once

#include <cstddef>
#include <cstdint>

namespace host {

/// Ends the process at once: stdio flushed, no exit handlers, no destructors
[[noreturn]] void ExitProcess(int code);
/// The same without a flush, for when a lock of stdio's or the loader's may never be free. The text goes to stderr as it is
[[noreturn]] void EndProcessNow(int code, const char* pText);
/// The process's arguments as UTF-8. Windows: from its UTF-16 command line, and the C library's narrow file calls take
/// UTF-8 from then on. First in main
char** GetArguments(int* pCount, char** ppArguments);
/// The process without address randomization, before any thread starts. Linux: it executes itself again once with the
/// arguments. True when it runs so; never on Windows
bool DisableAddressRandomization(char** ppArguments);
/// The user's own folder for programs' data, made if missing: its length, 0 when there is none
int GetDataHome(char* pOut, size_t capacity);
/// stderr goes where a person sees it: a terminal, a file or a pipe
bool IsStderrShown();

/// The executable's path as GetExecutablePath gives it, but in the game folder when the executable is in its "bin" (a
/// packaged folder whose own entry is a launcher): a caller strips the name and adds a file's. Its length
uint32_t GetGamePath(char* pOut, uint32_t capacity);
/// The path of a file of the game folder
void GetGameFile(char* pOut, size_t capacity, const char* pName);

}  // namespace host
