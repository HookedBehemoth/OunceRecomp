// The texels of a terrain file: channel by channel, each texel as the difference to the one before it in its row. The
// differences' lowest and second lowest four bits are in a plane each (two texels a byte), their other bytes in planes.
#include <type_traits>

#include "tera/tera_Node.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

struct TexelLayout {
    u32 channels;
    u32 size;   // a texel's bytes
};

TexelLayout GetTexelLayout(u32 format) {
    switch (format) {
        case 0x01: case 0x03: return {1, 1};
        case 0x05: case 0x07: case 0x09: return {1, 2};
        case 0x0a: case 0x0c: return {2, 2};
        case 0x0e: case 0x0f: case 0x10: case 0x11: return {3, 2};
        case 0x14: return {1, 4};
        case 0x15: case 0x17: case 0x19: return {2, 4};
        case 0x1a: return {3, 4};
        case 0x1e: case 0x20: case 0x22: case 0x23: return {4, 4};
        case 0x27: return {2, 8};
        case 0x28: case 0x2a: case 0x2c: return {4, 8};
        case 0x2f: return {4, 16};
        default: return {0, 0};
    }
}

/// One channel of one layer
template <typename T>
void DecodeChannel(u8* out, u32 channels, u32 channel, const u8* planes, u32 size) {
    const u32 count = size * size;
    const u8* low = planes;
    const u8* high = planes + count / 2;
    const u8* bytes = planes + count;
    constexpr u32 kZero = sizeof(T) == 1 ? 0x08 : 0x78;   // the difference 0
    const auto readBytes = [&](u32 at) {
        u32 value = 0;
        for (u32 i = 0; i + 1 < sizeof(T); i++) value |= static_cast<u32>(bytes[i * count + at]) << (8 + 8 * i);
        return value;
    };
    const auto write = [&](u32 texel, u32 value) {
        reinterpret_cast<T*>(out)[texel * channels + channel] = static_cast<T>(value);
    };
    for (u32 y = 0; y < size; y++) {
        const u32 row = y * size;
        u32 value = 0;
        for (u32 x = 0; x < size; x += 2) {   // (two texels, also at the end of an odd row)
            const u32 at = row + x;
            const u8 lowPair = low[at / 2];
            const u8 highPair = high[at / 2];
            value += (readBytes(at) | (highPair & 0xf0u) | (lowPair >> 4)) - kZero;
            write(at, value);
            value += (readBytes(at + 1) | ((highPair & 0xfu) << 4) | (lowPair & 0xfu)) - kZero;
            write(at + 1, value);
        }
    }
}

}  // namespace

bool DecodeTexels(u8* out, const u8* file, const Descriptor& desc) {
    const TexelLayout layout = GetTexelLayout(BaseFormat(desc.format));
    const u32 channelSize = layout.channels != 0 ? layout.size / layout.channels : 0;
    const u32 size = desc.texels + desc.border * 2u;
    const u32 count = size * size;
    const u32 layers = ((desc.flags >> 12) & 7u) + 1;
    for (u32 layer = 0; layer < layers; layer++) {
        const u32 start = layer * count * layout.size;
        for (u32 channel = 0; channel < layout.channels; channel++) {
            const u8* planes = file + start + channel * count * channelSize;
            switch (channelSize) {
                case 1: DecodeChannel<u8>(out + start, layout.channels, channel, planes, size); break;
                case 2: DecodeChannel<u16>(out + start, layout.channels, channel, planes, size); break;
                case 4: DecodeChannel<u32>(out + start, layout.channels, channel, planes, size); break;
                default: break;
            }
        }
    }
    return layout.channels <= layout.size;
}

}  // namespace tera
