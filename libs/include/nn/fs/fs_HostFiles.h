#pragma once

#include "nn/types.h"

/// The file system's way to the PC, which boot gives it before the game runs
namespace nn::fs {

struct HostFiles {
    const char* pRomFolder = nullptr;    ///< the RomFS
    const char* pUserFolder = nullptr;   ///< the saves
    /// The file on the PC that takes the place of a file of the RomFS ("UI/x.zs"). Null: there are no mods
    bool (*findModFile)(const char* pPath, char* pOut, size_t capacity) = nullptr;
    /// Calls add for each entry that mods have in a folder of the RomFS: whether there are any
    bool (*visitModFolder)(const char* pPath, void (*add)(void* pContext, const char* pName, bool isFolder, u64 size), void* pContext) = nullptr;
    /// Before each read of the game's
    void (*onRead)() = nullptr;
};
void SetHostFiles(const HostFiles& files);

namespace detail {
const HostFiles& GetHostFiles();
}

}  // namespace nn::fs
