// The textures of the text boxes' characters: made, plotted and given their texels.
#include "nn/util/util_MinMax.h"
#include "ui2d/ui2d_GlyphTexture.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_BitUtil.h"

namespace ui2d {

namespace {

constexpr s32 kStrideAlignment = 0x80;
constexpr u64 kMemoryAlignment = 0x1000;
constexpr s32 kMemoryKind = 2;
constexpr u8 kFull = 0xff;

}  // namespace

struct GlyphTexture::Texels {
    std::vector<u8> plotted;
    std::vector<u8> uploaded;   // what the texture has; empty: nothing yet
};

void GlyphTexture::Make(const MakeInfo& info) {
    pTexels = nullptr;
    width = info.width;
    height = info.height;

    nn::gfx::TextureDesc desc;
    desc.target = nn::gfx::NvnTextureTarget::Target2d;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    desc.depth = 1;
    desc.levels = 1;
    desc.format = nn::gfx::NvnFormat::R8;
    desc.stride = nn::util::AlignUp(width, kStrideAlignment);
    desc.flags = nn::gfx::NvnTextureFlags::Image | nn::gfx::NvnTextureFlags::LinearRenderTarget;

    if (info.pPool != nullptr && info.poolOffset >= 0) {
        poolOffset = info.poolOffset;
        pPool = info.pPool;
    } else {
        u64 align = 0;
        nn::gfx::Texture::CalcSizes(info.pDevice, desc, nullptr, &align);
        const u64 size = nn::util::AlignUp(static_cast<u64>(static_cast<s64>(width) * height), kMemoryAlignment);
        poolOffset = info.memory.pAllocator->Allocate(&pPool, kMemoryKind, size, align, info.memory.arguments[0], info.memory.arguments[1]);
        if (poolOffset < 0) return;
    }
    nn::gfx::Texture::Init(texture.GetStorage(), info.pDevice, desc, *static_cast<NvnMemoryPoolObject**>(pPool), poolOffset);
    texture.SetInitialized();

    nn::gfx::TextureView::SetDefaults(view.GetStorage());
    nn::gfx::TextureView::SetLevels(view.GetStorage(), 0, 1);
    nn::gfx::TextureView::SetLayers(view.GetStorage(), 0, 1);
    nn::gfx::TextureView::SetFormat(view.GetStorage(), nn::gfx::NvnFormat::R8);
    // (white, with the glyph's coverage as its alpha)
    nn::gfx::TextureView::SetSwizzle(view.GetStorage(), nn::gfx::NvnTextureSwizzle::One, nn::gfx::NvnTextureSwizzle::One, nn::gfx::NvnTextureSwizzle::One,
                                     nn::gfx::NvnTextureSwizzle::R);
    nn::gfx::TextureView::SetDepthStencilMode(view.GetStorage(), nn::gfx::NvnTextureDepthStencilMode::Depth);
    nn::gfx::TextureView::SetTarget(view.GetStorage(), nn::gfx::NvnTextureTarget::Target2d);
    view.SetInitialized(texture.GetNvnTexture());

    info.memory.pRegistrar->Register(&slot, &view);
    x = info.x;
    y = info.y;
    rowHeight = info.rowHeight;
}

void GlyphTexture::End(const EndInfo& info) {
    delete pTexels;
    pTexels = nullptr;
    width = 0;
    height = 0;
    info.memory.pRegistrar->Unregister(&slot, &view);
    view.Finalize(nullptr);   // (the device is not read)
    if (texture.IsInitialized()) {
        nn::gfx::Texture::Finalize(texture.GetNvnTexture());
        texture.SetFinalized();
    }
    if (pPool == nullptr) return;
    info.memory.pAllocator->Free(pPool, poolOffset, kMemoryKind, info.memory.arguments[0], info.memory.arguments[1]);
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
    rowHeight = nn::util::Max(rowHeight, heightInRow);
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
                const s32 frame = nn::util::Max(static_cast<s32>(style.frameWidth * sizes.GetWidth(character)), 1);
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
                    for (s32 j = 0; j < picture.width; ++j) pTo[j] = nn::util::Max(pTo[j], pFrom[j]);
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
    const s32 rows = nn::util::Min(y + rowHeight, height);
    const auto size = static_cast<std::ptrdiff_t>(rows) * width;
    std::vector<u8>& plotted = pTexels->plotted;
    std::vector<u8>& uploaded = pTexels->uploaded;
    if (rows <= 0 || static_cast<std::ptrdiff_t>(plotted.size()) < size) return false;
    if (uploaded.size() >= static_cast<usize>(size) && std::equal(plotted.begin(), plotted.begin() + size, uploaded.begin())) return false;
    const s32 region[6] = {0, 0, 0, width, rows, 1};
    nn::gfx::Texture::WriteTexels(texture.GetNvnTexture(), nullptr, reinterpret_cast<const nn::gfx::CopyRegion*>(region),
                                  plotted.data());
    if (uploaded.size() < static_cast<usize>(size)) uploaded.resize(static_cast<usize>(size));
    std::copy(plotted.begin(), plotted.begin() + size, uploaded.begin());
    return true;
}

}  // namespace ui2d
