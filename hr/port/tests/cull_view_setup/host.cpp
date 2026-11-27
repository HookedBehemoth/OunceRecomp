// Compares hr/port/cull/view_setup.cpp's cull_view_setup with the engine's 0x807cd670 under unicorn (emu.py): the
// data region is rebuilt from the case's writes at the emulator's address, the port's inputs are read from it at the
// engine's offsets, the port fills the slot in place (CullViewSlot is the exact layout), and the list's counter and
// the four slots are compared bitwise. Build (repository root):
//   g++ -std=c++20 -O2 -Ihr hr/port/tests/cull_view_setup/host.cpp hr/port/cull/view_setup.cpp -o <dir>/cvs
// Run: <dir>/cvs <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/cull/view_setup.h"

using namespace hr::port::cull;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x14000;
constexpr uint64_t kList = 0x0, kL = 0x1000, kVd = 0x6000, kViews = 0xc000;
constexpr int kSlots = 4;

template <class T>
T get(uint64_t a) {
    T v;
    std::memcpy(&v, (const void*)(uintptr_t)(kData + a), sizeof v);
    return v;
}
const ViewSetupByte* byte_at(uint64_t guest, uint64_t field) {
    return reinterpret_cast<const ViewSetupByte*>((uintptr_t)(guest + field));
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(4 + 0x830 * kSlots);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(data, 0, kRegion);
        uint32_t nw;
        rd(&nw, 4);
        for (uint32_t i = 0; i < nw; i++) {
            uint32_t off, size;
            rd(&off, 4), rd(&size, 4);
            rd((uint8_t*)data + off, size);
        }
        rd(after.data(), after.size());

        CullViewList list;
        list.counter = get<uint32_t>(kList + 0x10);
        list.count = get<uint32_t>(kList + 0x80);
        list.views = (CullViewSlot*)(uintptr_t)get<uint64_t>(kList + 0x88);
        ViewSetupSettings s;
        const uint64_t sa = get<uint64_t>(kL + 0xae8) - kData;
        s.unk_4e0 = get<uint8_t>(sa + 0x4e0);
        s.unk_520 = get<uint8_t>(sa + 0x520);
        s.unk_a40 = get<uint8_t>(sa + 0xa40);
        s.unk_19f8 = get<uint8_t>(sa + 0x19f8);
        ViewSetupScene l;
        l.params_680 = byte_at(get<uint64_t>(kL + 0x168), 0x680);
        l.settings = &s;
        l.unk_d14 = get<uint16_t>(kL + 0xd14);
        l.view_bits_e40 = get<uint32_t>(kL + 0xe40);
        l.view_bits_e44 = get<uint32_t>(kL + 0xe44);
        l.static_shadow_bits = get<uint8_t>(kL + 0x190c);
        l.obj_1b60_580 = byte_at(get<uint64_t>(kL + 0x1b60), 0x580);
        l.obj_2f08_560 = byte_at(get<uint64_t>(kL + 0x2f08), 0x560);
        l.unk_30f8 = get<uint64_t>(kL + 0x30f8);
        l.unk_3b39 = get<uint8_t>(kL + 0x3b39);
        l.unk_3b44 = get<uint32_t>(kL + 0x3b44);
        l.near_override = get<uint64_t>(kL + 0x3b70);
        ViewSetupViewData vd;
        vd.view_index = get<uint8_t>(kVd + 8);
        vd.camera_records = get<uint64_t>(kVd + 0x18);
        vd.near_depth_alt = get<uint32_t>(kVd + 0x54d0);
        vd.view_depth = get<uint32_t>(kVd + 0x54d4);
        vd.flags = get<uint16_t>(kVd + 0x54dc);
        ViewSetupRecords vr;
        vr.near_depth = get<uint32_t>(vd.camera_records - kData + 0x22c);
        vr.occluder = get<uint64_t>(vd.camera_records - kData + 0x2d0);

        cull_view_setup(list, l, vd, vr);
        uint8_t port[4 + 0x830 * kSlots];
        std::memcpy(port, &list.counter, 4);
        std::memcpy(port + 4, (const uint8_t*)data + kViews, 0x830 * kSlots);
        if (std::memcmp(port, after.data(), sizeof port) != 0) {
            size_t i = 0;
            while (port[i] == after[i]) i++;
            if (bad++ < 12)
                std::printf("case %u: first difference at %s+%zx: engine %02x port %02x\n", c,
                            i < 4 ? "counter" : "slots", i < 4 ? i : i - 4, after[i], port[i]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
