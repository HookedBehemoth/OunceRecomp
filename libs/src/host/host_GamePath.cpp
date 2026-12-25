#include <cstdio>
#include <cstring>

#include "host/host_File.h"
#include "host/host_Module.h"
#include "host/host_Process.h"

namespace host {

namespace {

/// The start of the last part of [pBegin, pEnd): after its last '/'
char* FindName(char* pBegin, char* pEnd) {
    while (pEnd > pBegin && pEnd[-1] != '/') --pEnd;
    return pEnd;
}

/// What marks a folder as the game's
constexpr char kMarker[] = "image.bin";

}  // namespace

uint32_t GetGamePath(char* pOut, uint32_t capacity) {
    const uint32_t length = static_cast<uint32_t>(GetExecutablePath(pOut, capacity));
    if (length == 0 || length >= capacity) return length;
    char* pName = FindName(pOut, pOut + length);
    if (pName - pOut < 5) return length;
    char* pFolder = FindName(pOut, pName - 1);
    if (pName - 1 - pFolder != 3 || std::memcmp(pFolder, "bin", 3) != 0) return length;
    char marker[kPathMax + 16];
    const size_t root = static_cast<size_t>(pFolder - pOut);
    if (root + sizeof(kMarker) >= sizeof(marker)) return length;
    std::memcpy(marker, pOut, root);
    std::memcpy(marker + root, kMarker, sizeof(kMarker));
    if (!GetPathKind(marker)) return length;
    std::memmove(pFolder, pName, std::strlen(pName) + 1);
    return static_cast<uint32_t>(std::strlen(pOut));
}

void GetGameFile(char* pOut, size_t capacity, const char* pName) {
    const uint32_t length = GetGamePath(pOut, static_cast<uint32_t>(capacity));
    char* pEnd = FindName(pOut, pOut + length);
    std::snprintf(pEnd, capacity - static_cast<size_t>(pEnd - pOut), "%s", pName);
}

}  // namespace host
