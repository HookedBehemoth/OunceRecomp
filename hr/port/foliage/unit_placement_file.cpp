// Verified against foliage_unit_placement_file_load 0x80c63b80..0x80c63e6c by line on 2026-11-27: 1 deviation fixed
// foliage_unit_placement_file_load 0x80c63b80..0x80c63e6c. Inputs: unit_placement_file.h.
#include "port/foliage/unit_placement_file.h"

namespace hr::port::foliage {

bool foliage_unit_placement_file_load(UnitRecord& rec, PlacementLoadHandle& handle, std::string_view folder,
                                      std::string_view banc, PlacementLoadRequest& request) {
    if (rec.enabled == 0) return false;                          // cbz w8 (0x80c63ba8)
    rec.flags &= 0xfeu;                                          // and #0xfffffffe; str (0x80c63bd4)
    const std::string_view kind = placement_kind_name(rec.kind); // 0x80c63bd8..0x80c63bf0

    // 0x80c63bf4..0x80c63d08: "Foliage/Placement/%s/%s.%s.flnt" with (folder, banc, kind), into a 0x100-byte buffer
    request.path = "Foliage/Placement/";
    request.path += folder;
    request.path += '/';
    request.path += banc;
    request.path += '.';
    request.path += kind;
    request.path += ".flnt";
    // the writer (f_80382a80 / f_80382ce0) copies at most cap - len - 1 bytes into the 0x100-byte buffer: the first
    // 0xff characters
    if (request.path.size() > 0xff) request.path.resize(0xff);
    // 0x80c63d0c..0x80c63d44: "Foliage:%s(%s)" with (kind, banc) (f_803874a0; the kind re-read from +0xc)
    request.label = "Foliage:";
    request.label += placement_kind_name(rec.kind);
    request.label += '(';
    request.label += banc;
    request.label += ')';
    if (request.label.size() > 0xff) request.label.resize(0xff);   // f_803874a0's buffer: a0+0xc, 0x100 bytes

    if (!(handle.state & 2u)) {                                  // tbnz #1 (0x80c63dd4)
        handle.status = 0;                                       // 0x80c63ddc
        handle.state = (uint8_t)((handle.state & 0xf0u) | 2u);  // 0x80c63dd8 / 0x80c63dec
        handle.unk_01 = 1;                                       // 0x80c63df8
        return true;                                             // f_8002f220(g_84ea2fe0, handle, path, args) 0x80c63e08
    }
    handle.status = 8;                                           // B13..B15 (after the debug print) 0x80c63e44
    return false;
}

}  // namespace hr::port::foliage
