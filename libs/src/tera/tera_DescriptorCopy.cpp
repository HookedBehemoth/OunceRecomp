#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

#include "nn/util/util_MinMax.h"
#include "tera/tera_Node.h"

namespace tera {
namespace {

template <typename CharT, s32 N>
void CopyString(InlineString<CharT, N>& out, const InlineString<CharT, N>& in) {
    in.top[in.size - 1] = 0;
    if (out.top != in.top) {
        const s32 length = in.top != nullptr ? static_cast<s32>(std::char_traits<CharT>::length(in.top)) : 0;
        const s32 copied = nn::util::Min(length, out.size - 1);
        std::memcpy(out.top, in.top, static_cast<usize>(copied) * sizeof(CharT));
        out.top[copied] = 0;
    }
    // (the whole buffer too)
    std::memcpy(out.buffer, in.buffer, sizeof(out.buffer));
}

}  // namespace

void Descriptor::CopyFrom(const Descriptor& other) {
    id = other.id;
    texels = other.texels;
    border = other.border;
    format = other.format;
    flags = other.flags;
    load_flags = other.load_flags;
    std::copy(std::begin(other.dependency_kinds), std::end(other.dependency_kinds), dependency_kinds);
    std::copy(std::begin(other.dependency_slots), std::end(other.dependency_slots), dependency_slots);
    gpu_align = other.gpu_align;
    gpu_size = other.gpu_size;
    cpu_align = other.cpu_align;
    cpu_size = other.cpu_size;
    extra_align = other.extra_align;
    extra_size = other.extra_size;
    unk_28 = other.unk_28;
    unk_30 = other.unk_30;
    unk_34 = other.unk_34;
    CopyString(name, other.name);
    CopyString(type_name, other.type_name);
    type_name_length = other.type_name_length;
    CopyString(short_name, other.short_name);
    short_name_length = other.short_name_length;
    CopyString(path, other.path);
    resource_type =
        other.resource_type != nullptr ? other.resource_type->Clone(type_buffer, sizeof(type_buffer)) : nullptr;
}

}  // namespace tera
