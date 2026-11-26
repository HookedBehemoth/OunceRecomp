// cmp_check: the comparator's core (hr/compare.h) offline, on files: the game's targets as HRCMP1 files
// (work/handover/tools/integration/cmp_from_dump.py, or the comparator's diverging pair) against an hr frame's
// output (hrhost/mirror_draw.cpp: bloom/<name>.bin, trace.tsv / trace.bin).
//   meson compile -C build/zoo cmp_check
//   build/zoo/hrhost/cmp_check GAME_DIR HR_DIR [READS]
// GAME_DIR: order.txt (the target names in pass order, else <name>.cmp's or game_<name>.cmp's names) and those files;
// HR_DIR: hr_<name>.cmp (the comparator's diverging pair, with its draws) or bloom/<name>.bin and trace.*; READS: work/verify/reads.txt (the block words)
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>

#include "hr/compare.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: cmp_check GAME_DIR HR_DIR [READS]\n");
        return 2;
    }
    const std::string gdir = argv[1], zdir = argv[2];
    std::vector<std::string> order;
    std::ifstream of(gdir + "/order.txt");
    for (std::string l; std::getline(of, l);)
        if (!l.empty()) order.push_back(l);
    std::string prefix;
    if (order.empty())   // (the comparator's compare_<present>/: game_<name>.cmp)
        for (const auto& e : std::filesystem::directory_iterator(gdir)) {
            const std::string f = e.path().filename().string();
            if (f.rfind("game_", 0) == 0 && f.size() > 9 && f.substr(f.size() - 4) == ".cmp") order.push_back(f.substr(5, f.size() - 9)), prefix = "game_";
        }
    std::string error;
    std::map<std::string, hr::cmp::Target> game, ours;
    std::vector<hr::cmp::Draw> draws;
    std::set<uint64_t> keys;
    for (const std::string& n : order) {
        hr::cmp::Target g, z;
        if (!hr::cmp::read_target(gdir + "/" + prefix + n + ".cmp", g, error)) {
            std::fprintf(stderr, "cmp_check: %s\n", error.c_str());
            return 1;
        }
        for (const auto& d : g.draws) keys.insert(d.keys[0]), keys.insert(d.keys[1]);
        game[n] = std::move(g);
        z.name = n;
        std::string e2;
        if (hr::cmp::read_target(zdir + "/hr_" + n + ".cmp", z, e2)) {   // (the comparator's diverging pair)
            for (auto& d : z.draws) {   // (the pair's draws are its aligned rendering's: of the target's extent)
                d.extent = std::to_string(z.image.width) + "x" + std::to_string(z.image.height);
                draws.push_back(d);
            }
            ours[n] = std::move(z);
        } else if (hr::cmp::read_hstex(zdir + "/bloom/" + n + ".bin", z.image, error)) ours[n] = std::move(z);
        else std::printf("(%s)\n", error.c_str());
    }
    std::string tsv, bin;
    if (std::ifstream(zdir + "/trace.tsv")) {
        std::ifstream t(zdir + "/trace.tsv", std::ios::binary), b(zdir + "/trace.bin", std::ios::binary);
        tsv.assign(std::istreambuf_iterator<char>(t), {}), bin.assign(std::istreambuf_iterator<char>(b), {});
        if (!hr::cmp::parse_trace(tsv, bin, draws, error)) {
            std::fprintf(stderr, "cmp_check: %s\n", error.c_str());
            return 1;
        }
    }
    hr::cmp::Reads reads;
    const bool have_reads = argc > 3 && hr::cmp::load_reads(argv[3], std::vector<uint64_t>(keys.begin(), keys.end()), reads, error);
    if (argc > 3 && !have_reads) std::fprintf(stderr, "cmp_check: %s\n", error.c_str());
    std::printf("hr: %zu traced draws; game: %zu targets\n", draws.size(), game.size());
    const hr::cmp::Report r = hr::cmp::compare_frame(order, game, ours, draws, have_reads ? &reads : nullptr);
    for (const std::string& l : r.lines) std::printf("%s\n", l.c_str());
    for (const std::string& l : r.full) std::printf("%s\n", l.c_str());
    std::printf("first divergence: %s\n", r.diverged ? (r.target + " (" + r.klass + ")").c_str() : "none");
    return 0;
}
