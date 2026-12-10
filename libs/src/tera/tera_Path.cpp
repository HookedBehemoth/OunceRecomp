#include "nn/util/util_MinMax.h"
#include "tera/tera_Path.h"

#include <cstring>
#include <string_view>

namespace tera {
namespace {

constexpr s32 kMaxPath = 0x200;

// A text of a given size, with its end
struct PathText {
    char* text;
    s32 size;
    s32 length = 0;

    void Append(std::string_view part) {
        const s32 count = nn::util::Min(static_cast<s32>(part.size()), size - 1 - length);
        std::memcpy(text + length, part.data(), static_cast<usize>(count));
        length += count;
        text[length] = '\0';
    }
    void Append(char c) { Append(std::string_view(&c, 1)); }
    void Cut(s32 newLength) {
        length = newLength;
        text[length] = '\0';
    }
    std::string_view View() const { return {text, static_cast<usize>(length)}; }
};

// Without the names between two '%'
void AppendWithoutVariables(PathText* out, std::string_view path) {
    while (true) {
        const usize start = path.find('%');
        out->Append(path.substr(0, start));
        if (start == path.npos) return;
        const usize end = path.find('%', start + 1);
        if (end == path.npos) {
            out->Append(path.substr(start));
            return;
        }
        path.remove_prefix(end + 1);
    }
}

void ReplaceSlashes(PathText* path, char separator, bool lower) {
    for (s32 i = 0; i < path->length; i++) {
        char& c = path->text[i];
        if (c == '/' || c == '\\') {
            c = separator;
        } else if (lower && c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
    }
}

// Takes the last part of a path away; false when there is none that can go
bool RemoveLastPart(PathText* path, char separator) {
    const usize at = path->View().rfind(separator);
    if (at == std::string_view::npos || at == 0) return false;
    const std::string_view last = path->View().substr(at + 1);
    if (last == "." || last == "..") return false;
    path->Cut(static_cast<s32>(at));
    return true;
}

// Takes "." and ".." out
void ResolveDots(PathText* out, std::string_view path, char separator) {
    while (true) {
        const usize end = path.find(separator);
        const std::string_view part = path.substr(0, end);
        const bool isGone = (part == ".." && RemoveLastPart(out, separator)) || (part == "." && out->length != 0);
        if (!isGone) {
            // (a '/' whatever the separator is)
            if (out->length != 0) out->Append('/');
            out->Append(part);
        }
        if (end == path.npos) return;
        path.remove_prefix(end + 1);
    }
}

}  // namespace

void NormalizePath(char* out, s32 size, const char* path, char separator, bool lower) {
    PathText text{out, size};
    text.Cut(0);
    AppendWithoutVariables(&text, path != nullptr ? path : "");
    ReplaceSlashes(&text, separator, lower);

    const char dot[] = {'.', separator, '\0'};
    if (text.View().find(dot) == std::string_view::npos) return;
    char copy[kMaxPath];
    PathText whole{copy, kMaxPath};
    whole.Append(text.View());
    text.Cut(0);
    ResolveDots(&text, whole.View(), separator);
}

}  // namespace tera
