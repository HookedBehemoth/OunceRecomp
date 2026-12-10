#include <cstring>

#include "nn/util/util_MinMax.h"
#include "tera/tera_Node.h"
#include "tera/tera_Path.h"

namespace tera {

void Scene::SetFolder(const char* const& path, bool normalize) {
    InlineString<char, 0x100>& folder = folders[0];
    if (normalize) {
        NormalizePath(folder.top, folder.size, path, '/', false);
    } else if (folder.top != path) {
        const s32 length = path != nullptr ? static_cast<s32>(std::strlen(path)) : 0;
        const s32 count = nn::util::Min(length, folder.size - 1);
        std::memcpy(folder.top, path, static_cast<usize>(count));
        folder.top[count] = '\0';
    }

    const char* slash = std::strrchr(folder.top, '/');
    folder_name = slash != nullptr ? slash + 1 : folder.top;

    flags &= ~Flag_FolderHasDevice;
    if (std::strchr(folder.top, ':') != nullptr) flags |= Flag_FolderHasDevice;
}

}  // namespace tera
