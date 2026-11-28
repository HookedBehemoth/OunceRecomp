// (Windows) What the renderer calls in the executable (api/host_exports.h) is imported through an import library of
// that list (renderer/meson.build: ounce_host.lib from host_exports.def, the module named "ounce_host.exe"), delay-loaded:
// the executable's file name is the game's, which the DLL cannot name, so the delay-load helper is told that
// "ounce_host.exe" is the process's own module, and then binds each import by name as the loader would. Linux needs
// nothing: ounce_renderer.so's undefined os_* bind to the executable's exports when the loader maps it.
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <delayimp.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
FARPROC WINAPI host_module(unsigned notify, PDelayLoadInfo info) {
    if (notify == dliNotePreLoadLibrary && _stricmp(info->szDll, "ounce_host.exe") == 0)
        return reinterpret_cast<FARPROC>(GetModuleHandleW(nullptr));
    return nullptr;
}
FARPROC WINAPI host_missing(unsigned notify, PDelayLoadInfo info) {
    if (notify == dliFailGetProc && info->dlp.fImportByName)
        std::fprintf(stderr, "ounce_renderer: the executable does not export %s (renderer/api/host_exports.h)\n", info->dlp.szProcName);
    else
        std::fprintf(stderr, "ounce_renderer: the executable's imports could not be bound (%s)\n", info->szDll);
    std::abort();
}
}  // namespace

extern "C" const PfnDliHook __pfnDliNotifyHook2 = host_module;
extern "C" const PfnDliHook __pfnDliFailureHook2 = host_missing;
#endif
