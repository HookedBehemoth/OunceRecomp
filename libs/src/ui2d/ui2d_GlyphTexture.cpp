// The textures of the text boxes' characters: made, plotted and given their texels.
#include "ui2d/ui2d_GlyphTexture.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_NvnBackend.h"
#include "nvn/nvn_Procs.h"

namespace ui2d {

namespace {

constexpr u32 kFormat_R8 = 1;
constexpr u32 kTarget_2D = 1;
constexpr u32 kSwizzle_One = 1;
constexpr u32 kSwizzle_Red = 2;
constexpr u32 kTextureFlags = 0x44;     // an image, linear
constexpr s32 kStrideAlignment = 0x80;
constexpr u64 kMemoryAlignment = 0x1000;
constexpr s32 kMemoryKind = 2;
constexpr usize kVirtual_Allocate = 0x18 / 8;
constexpr usize kVirtual_Free = 0x28 / 8;
constexpr usize kVirtual_Register = 0x10 / 8;
constexpr usize kVirtual_Unregister = 0x18 / 8;
constexpr u8 kFull = 0xff;

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

struct Builder {
    alignas(8) u8 data[0x80] = {};
};

}  // namespace

struct GlyphTexture::Texels {
    std::vector<u8> plotted;
    std::vector<u8> uploaded;   // what the texture has; empty: nothing yet
};

void GlyphTexture::Make(const MakeInfo& info) {
    const nvn::Procs& nvn = Nvn();
    const engine::Calls& calls = engine::GetCalls();
    void* pDevice = nn::gfx::GetNvnDevice(info.pDevice);
    pTexels = nullptr;
    width = info.width;
    height = info.height;

    Builder builder;
    nvn.TextureBuilderSetDevice(builder.data, pDevice);
    nvn.TextureBuilderSetDefaults(builder.data);
    nvn.TextureBuilderSetWidth(builder.data, static_cast<u32>(width));
    nvn.TextureBuilderSetHeight(builder.data, static_cast<u32>(height));
    nvn.TextureBuilderSetDepth(builder.data, 1);
    nvn.TextureBuilderSetLevels(builder.data, 1);
    nvn.TextureBuilderSetTarget(builder.data, kTarget_2D);
    nvn.TextureBuilderSetFormat(builder.data, kFormat_R8);
    nvn.TextureBuilderSetStride(builder.data, (width + kStrideAlignment - 1) & ~(kStrideAlignment - 1));
    nvn.TextureBuilderSetFlags(builder.data, kTextureFlags);

    if (info.pPool != nullptr && info.poolOffset >= 0) {
        poolOffset = info.poolOffset;
        pPool = info.pPool;
    } else {
        const u64 size = (static_cast<u64>(static_cast<s64>(width) * height) + kMemoryAlignment - 1) & ~(kMemoryAlignment - 1);
        poolOffset = calls.ui_memory_allocate(engine::GetVirtual(info.memory.pAllocator, kVirtual_Allocate), info.memory.pAllocator,
                                              &pPool, kMemoryKind, size, nvn.TextureBuilderGetStorageAlignment(builder.data),
                                              info.memory.arguments[0], info.memory.arguments[1]);
        if (poolOffset < 0) return;
    }
    nvn.TextureBuilderSetStorage(builder.data, *static_cast<void**>(pPool), poolOffset);
    nvn.TextureInitialize(texture.GetStorage(), builder.data);
    texture.SetInitialized();

    nvn.TextureViewSetDefaults(view.GetStorage());
    nvn.TextureViewSetLevels(view.GetStorage(), 0, 1);
    nvn.TextureViewSetLayers(view.GetStorage(), 0, 1);
    nvn.TextureViewSetFormat(view.GetStorage(), kFormat_R8);
    nvn.TextureViewSetSwizzle(view.GetStorage(), kSwizzle_One, kSwizzle_One, kSwizzle_One, kSwizzle_Red);
    nvn.TextureViewSetDepthStencilMode(view.GetStorage(), 0);
    nvn.TextureViewSetTarget(view.GetStorage(), kTarget_2D);
    view.SetInitialized(texture.GetNvnTexture());

    calls.ui_texture_register(engine::GetVirtual(info.memory.pRegistrar, kVirtual_Register), info.memory.pRegistrar, &slot, &view);
    x = info.x;
    y = info.y;
    rowHeight = info.rowHeight;
}

void GlyphTexture::End(const EndInfo& info) {
    const engine::Calls& calls = engine::GetCalls();
    delete pTexels;
    pTexels = nullptr;
    width = 0;
    height = 0;
    calls.ui_texture_register(engine::GetVirtual(info.memory.pRegistrar, kVirtual_Unregister), info.memory.pRegistrar, &slot, &view);
    view.Finalize();
    if (texture.IsInitialized()) {
        Nvn().TextureFinalize(texture.GetNvnTexture());
        texture.SetFinalized();
    }
    if (pPool == nullptr) return;
    calls.ui_memory_free(engine::GetVirtual(info.memory.pAllocator, kVirtual_Free), info.memory.pAllocator, pPool, poolOffset,
                         kMemoryKind, info.memory.arguments[0], info.memory.arguments[1]);
    pPool = nullptr;
    poolOffset = -1;
}

void GlyphTexture::BeginPlots() {
    x = 0;
    y = 0;
    rowHeight = 0;
    if (!IsMade()) return;
    if (pTexels == nullptr) pTexels = new Texels;
    pTexels->plotted.assign(static_cast<usize>(width) * static_cast<usize>(height), 0);
}

bool GlyphTexture::TakeCell(s32& outX, s32& outY, s32 cellWidth, s32 cellHeight) {
    if (x > 0) x -= Overlap;
    if (width < x + cellWidth + CellMargin) {
        x = 0;
        y = rowHeight + (y != 0 ? y - Overlap : 0);
        rowHeight = 0;
    }
    const s32 heightInRow = cellHeight + CellMargin;
    if (height < y + heightInRow) {
        outX = 0;
        outY = 0;
        return false;
    }
    outX = x;
    outY = y;
    x += cellWidth + CellMargin;
    rowHeight = std::max(rowHeight, heightInRow);
    return true;
}

void GlyphTexture::Plot(const GlyphPicture& picture, GlyphPlace& place, bool isMissing, const GlyphStyle& style,
                        const CharacterSizes& sizes, s32 character) {
    const s32 bold = style.GetBoldWidth();
    const s32 cellWidth = picture.width + bold;
    const s32 cellHeight = picture.GetHeight();
    s32 cellX;
    s32 cellY;
    if (!TakeCell(cellX, cellY, cellWidth, cellHeight)) return;
    constexpr s32 kInset = CellMargin / 2;
    const auto row = [&](s32 index) { return pTexels->plotted.data() + static_cast<s64>(cellY + index) * width + cellX; };
    // (a cell wider than the texture has a place, as in the game, but no texels)
    if (pTexels != nullptr && !pTexels->plotted.empty() && cellWidth + CellMargin <= width && cellWidth >= 0) {
        for (s32 i = 0; i < cellHeight + CellMargin; ++i) std::memset(row(i), 0, static_cast<usize>(cellWidth + CellMargin));
        if (isMissing) {
            const u32 missing = style.GetMissing();
            if (missing == GlyphStyle::Missing_Frame || missing == GlyphStyle::Missing_Box) {
                for (s32 i = 0; i < cellHeight; ++i) std::memset(row(i + kInset) + kInset, kFull, static_cast<usize>(cellWidth));
            }
            if (missing == GlyphStyle::Missing_Frame) {
                const s32 frame = std::max(static_cast<s32>(style.frameWidth * sizes.GetWidth(character)), 1);
                for (s32 i = frame; i < cellHeight - frame && cellWidth > frame * 2; ++i) {
                    std::memset(row(i + kInset) + kInset + frame, 0, static_cast<usize>(cellWidth - frame * 2));
                }
            }
        } else if (bold != 0) {
            // The picture again, each time a texel further
            for (s32 i = 0; i < cellHeight; ++i) {
                const u8* pFrom = picture.pTexels + static_cast<s64>(i) * picture.width;
                for (s32 shift = 0; shift < bold; ++shift) {
                    u8* pTo = row(i + kInset) + kInset + shift;
                    for (s32 j = 0; j < picture.width; ++j) pTo[j] = std::max(pTo[j], pFrom[j]);
                }
            }
        } else if (picture.width > 0) {
            for (s32 i = 0; i < cellHeight; ++i) {
                std::memcpy(row(i + kInset) + kInset, picture.pTexels + static_cast<s64>(i) * picture.width,
                            static_cast<usize>(picture.width));
            }
        }
    }
    place.left = static_cast<f32>(cellX + 1) / static_cast<f32>(width);
    place.top = static_cast<f32>(cellY + 1) / static_cast<f32>(height);
    place.width = static_cast<f32>(cellWidth + Overlap) / static_cast<f32>(width);
    place.height = static_cast<f32>(cellHeight + Overlap) / static_cast<f32>(height);
}

const u8* GlyphTexture::GetPlotted() const {
    return pTexels != nullptr && !pTexels->plotted.empty() ? pTexels->plotted.data() : nullptr;
}

bool GlyphTexture::EndPlots() {
    if (!IsMade() || pTexels == nullptr) return false;
    const s32 rows = std::min(y + rowHeight, height);
    const auto size = static_cast<std::ptrdiff_t>(rows) * width;
    std::vector<u8>& plotted = pTexels->plotted;
    std::vector<u8>& uploaded = pTexels->uploaded;
    if (rows <= 0 || static_cast<std::ptrdiff_t>(plotted.size()) < size) return false;
    if (uploaded.size() >= static_cast<usize>(size) && std::equal(plotted.begin(), plotted.begin() + size, uploaded.begin())) return false;
    const s32 region[6] = {0, 0, 0, width, rows, 1};
    Nvn().TextureWriteTexels(texture.GetNvnTexture(), nullptr, region, plotted.data());
    if (uploaded.size() < static_cast<usize>(size)) uploaded.resize(static_cast<usize>(size));
    std::copy(plotted.begin(), plotted.begin() + size, uploaded.begin());
    return true;
}

}  // namespace ui2d
