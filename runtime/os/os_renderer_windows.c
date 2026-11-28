/* (Windows) The executable links ounce_renderer.dll through its import library, delay-loaded (ounce/builder link.rs), so a
   DLL that is missing, or lacks a function, stops the game with this message instead of the loader's before main. Its
   own imports from the executable resolve through renderer/vk_host_windows.cpp. */
#if defined(_WIN32)   /* (sources.txt lists both systems' files: each compiles on its own) */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <delayimp.h>
#include <stdio.h>

static FARPROC WINAPI renderer_missing(unsigned notify, PDelayLoadInfo info) {
    char msg[512];
    if (notify == dliFailLoadLib)
        snprintf(msg, sizeof msg, "The game cannot start: %s is missing beside its executable (error %lu).", info->szDll,
                 (unsigned long)info->dwLastError);
    else if (notify == dliFailGetProc && info->dlp.fImportByName)
        snprintf(msg, sizeof msg, "The game cannot start: %s has no %s (it belongs to another build).", info->szDll,
                 info->dlp.szProcName);
    else
        return NULL;
    fprintf(stderr, "%s\n", msg);
    MessageBoxA(NULL, msg, "Ounce", MB_OK | MB_ICONERROR);
    ExitProcess(1);
    return NULL;
}
const PfnDliHook __pfnDliFailureHook2 = renderer_missing;
#endif
