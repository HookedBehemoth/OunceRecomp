#include "camera_alpha_inputs.h"

#include <cstring>

#include "guest_objects.h"

namespace hr {

bool parse_camera_alpha(const GuestObjects* go, CameraAlphaInputs& out, std::string& why) {
    out.valid = false;
    if (!go) return why = "no guest objects", false;
    const auto recs = go->records(GuestTag::kCameraAlpha);
    if (recs.empty()) return why = "no camera alpha record", false;
    const std::vector<uint8_t>& b = recs.back()->bytes;
    if (b.size() < sizeof(CameraAlphaRecHead)) return why = "a short camera alpha record", false;
    std::memcpy(&out.head, b.data(), sizeof out.head);
    const CameraAlphaRecHead& h = out.head;
    size_t at = sizeof h;
    const size_t n = (size_t)h.depth_count + h.colour_count;
    if (b.size() < at + n * sizeof(CameraAlphaRecItem)) return why = "a short camera alpha record (items)", false;
    out.items.resize(n);
    if (n) std::memcpy(out.items.data(), b.data() + at, n * sizeof(CameraAlphaRecItem));
    at += n * sizeof(CameraAlphaRecItem);
    auto take = [&](uint32_t bytes, std::vector<uint8_t>& v) {
        if (b.size() < at + bytes) return false;
        v.assign(b.begin() + (ptrdiff_t)at, b.begin() + (ptrdiff_t)(at + bytes));
        at += bytes;
        return true;
    };
    if (!take(h.view_block.copy_bytes, out.view) || !take(h.results.copy_bytes, out.results)) return why = "a short camera alpha record (blocks)", false;
    out.item_blocks.resize(n);
    for (size_t i = 0; i < n; i++)
        if (!take(out.items[i].block.copy_bytes, out.item_blocks[i])) return why = "a short camera alpha record (item blocks)", false;
    out.valid = true;
    return true;
}

}  // namespace hr
