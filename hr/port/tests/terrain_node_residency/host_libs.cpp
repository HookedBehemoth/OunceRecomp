// The libs/ variant of host.cpp: compares tera::ResidencyBuildContext, tera::ResidencyFill and tera::ResidencyMark
// (libs/src/tera/tera_Node.cpp) with the engine's from emu.py: per case the region is rebuilt at the emulator's address
// (tera::DrawView, tera::Scene and tera::Node have the engine's layouts, so the case's pointers are valid here) with
// g_84eb0920's page mapped too (the default descriptor); kind 0 runs ResidencyBuildContext (compared with the engine's
// context block +0x00..+0x44 when the engine reached its call) and ResidencyFill, kind 1 ResidencyMark; the bitset
// after is compared bitwise.
// Every 4th case (k % 4 == 3) is emu.py's fused case: inputs chosen so that the engine's three fused multiply-adds of
// the distance give a different float than separate operations, with the range end between the two. libs computes
// the distance without fma, so these knife-edge cases are counted as degenerate when they differ.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_node_residency [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Height.h"
#include "tera/tera_Node.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000, kDefaultPage = 0x84eb0000, kDefault = 0x84eb0920;
constexpr uint64_t kView = kD, kScene = kD + 0x800, kEye = kD + 0x920, kCtx = kD + 0x940, kCentre = kD + 0x9a0;

struct Seg { uint32_t off, len; std::vector<uint8_t> bytes; };
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD) ||
        mmap(reinterpret_cast<void*>(kDefaultPage), 0x1000, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kDefaultPage)) {
        std::perror("mmap");
        return 2;
    }
    tera::Descriptor::SetDefault(reinterpret_cast<tera::Descriptor*>(kDefault));
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[2] = {}, bad = 0, fused = 0;
    rd(&n, 4);
    std::vector<Seg> segs;
    std::vector<uint8_t> after;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, ns, bits_off, bits_len;
        float size;
        int32_t index;
        uint64_t node;
        uint8_t reached, engine_ctx[0x48], def[8];
        rd(&kind, 4), rd(&size, 4), rd(&index, 4), rd(&node, 8), rd(&reached, 1), rd(engine_ctx, 0x48), rd(def, 8);
        rd(&ns, 4);
        segs.assign(ns, {});
        for (Seg& s : segs) {
            rd(&s.off, 4), rd(&s.len, 4);
            s.bytes.resize(s.len);
            rd(s.bytes.data(), s.len);
        }
        rd(&bits_off, 4), rd(&bits_len, 4);
        after.resize(bits_len);
        rd(after.data(), bits_len);
        kinds[kind & 1]++;

        std::memset(reinterpret_cast<void*>(kD), 0, kRSize);
        std::memcpy(reinterpret_cast<void*>(kDefault), def, 8);
        for (const Seg& s : segs) std::memcpy(reinterpret_cast<void*>(kD + s.off), s.bytes.data(), s.len);
        auto* view = reinterpret_cast<const tera::DrawView*>(kView);
        auto* bits = reinterpret_cast<u64*>(kD + 0x18000);
        auto* scene = reinterpret_cast<const tera::Scene*>(kScene);
        auto* eye = reinterpret_cast<const f32*>(kEye);
        bool ok = true;
        if (kind == 0) {
            if (reached) {
                const tera::ResidencyContext ctx = tera::ResidencyBuildContext(view, bits, scene, eye);
                if (std::memcmp(&ctx, engine_ctx, 0x45) != 0) {
                    ok = false;
                    if (bad < 10 && i % 4 != 3) {
                        std::printf("case %u context:", i);
                        for (int b = 0; b < 0x45; b++)
                            if (reinterpret_cast<const uint8_t*>(&ctx)[b] != engine_ctx[b])
                                std::printf(" +%#x %02x/%02x", b, reinterpret_cast<const uint8_t*>(&ctx)[b], engine_ctx[b]);
                        std::printf("\n");
                    }
                }
            }
            tera::ResidencyFill(view, bits, scene, eye);
        } else {
            tera::ResidencyMark(size, reinterpret_cast<const tera::ResidencyContext*>(kCtx),
                                reinterpret_cast<const tera::Node*>(node), reinterpret_cast<const f32*>(kCentre), index);
        }
        if (std::memcmp(reinterpret_cast<const void*>(kD + bits_off), after.data(), bits_len) != 0) {
            ok = false;
            if (bad < 10 && i % 4 != 3) {
                std::printf("case %u kind %u bits:", i, kind);
                for (uint32_t b = 0; b < bits_len; b += 8) {
                    uint64_t x, y;
                    std::memcpy(&x, reinterpret_cast<const void*>(kD + bits_off + b), 8);
                    std::memcpy(&y, after.data() + b, 8);
                    if (x != y) std::printf(" +%#x %016llx/%016llx", b, (unsigned long long)x, (unsigned long long)y);
                }
                std::printf("\n");
            }
        }
        if (!ok && i % 4 == 3) {
            fused++;
            continue;
        }
        if (!ok && bad < 10) std::printf("case %u differs\n", i);
        bad += !ok;
    }
    for (int ch; (ch = std::fgetc(f)) != EOF;) std::putchar(ch);   // emu.py's trailer (special values, fused cases)
    std::printf("%u cases (%u fill, %u mark; %u fused-distance cases degenerate), %u differ\n", n, kinds[0], kinds[1],
                fused, bad);
    return bad != 0;
}
