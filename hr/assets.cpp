// The game's files (assets.h).
#include "assets.h"

#include "palette.h"

#include <cstdio>
#include <cstring>
#include <filesystem>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hr {

bool Assets::open(const std::string& root, const std::string& store_dir, std::string& error) {
    romfs = std::make_unique<Romfs>(root);
    if (!romfs->ok()) return error = romfs->error(), false;
    std::vector<uint8_t> b;
    Bfres strings;
    if (!romfs->read("Shader/ExternalBinaryString.bfres.zs", b, &error) || !strings.parse(std::move(b), nullptr, error) ||
        !strings.external_strings(ext))
        return error = "external strings: " + error, false;
    // (the texture unification table: gfx_module_unifytex_load 0x831dca20 formats "System/Gfx/UnifyTex.%s.byml" with
    // "Product" (0x831dcbb8..0x831dcbd8). The romfs holds it under the file system's versioned name
    // (UnifyTex.Product.<version>.byml.zs); the version lookup is not traced, so the one such file is taken)
    std::string unify;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root + "/System/Gfx", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("UnifyTex.Product.", 0) != 0 || n.size() < 8 || n.compare(n.size() - 8, 8, ".byml.zs") != 0) continue;
        if (!unify.empty()) return error = "System/Gfx: more than one UnifyTex.Product file (" + unify + ", " + n + ")", false;
        unify = n;
    }
    if (!unify.empty() && romfs->read("System/Gfx/" + unify, b, &error) && !byml_string_map(b, unify_tex))
        return error = "System/Gfx/" + unify + ": not a BYML dictionary of strings", false;
    return store.open(store_dir, error);
}

const Bfsha* Assets::archive(const std::string& name, std::string& error) {
    if (auto it = archives_.find(name); it != archives_.end()) return it->second.get();
    std::string file;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(romfs->root() + "/Shader", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind(name + ".", 0) == 0 && n.size() > 9 && n.compare(n.size() - 9, 9, ".bfsha.zs") == 0) file = n;
    }
    if (file.empty()) return error = "no shader archive " + name, nullptr;
    auto a = std::make_unique<Bfsha>();
    // (kept decompressed: <cache>/<file>.raw, a 32-byte header (magic, the source's size and mtime, the size) then the
    // bytes, mapped; made again when the source differs)
    struct stat src{};
    const std::string src_path = romfs->root() + "/Shader/" + file;
    const bool cache = !cache_dir.empty() && stat(src_path.c_str(), &src) == 0;
    const std::string raw = cache_dir + "/" + file + ".raw";
    const uint64_t magic = 0x3157415241485352ull;   // ("RSHARAW1")
    auto mapped = [&]() -> bool {
        const int fd = ::open(raw.c_str(), O_RDONLY);
        if (fd < 0) return false;
        struct stat st{};
        uint64_t h[4] = {};
        bool ok = fstat(fd, &st) == 0 && st.st_size >= 32 && ::pread(fd, h, 32, 0) == 32 && h[0] == magic && h[1] == (uint64_t)src.st_size &&
                  h[2] == (uint64_t)src.st_mtim.tv_sec * 1000000000ull + src.st_mtim.tv_nsec && h[3] + 32 == (uint64_t)st.st_size;
        void* m = ok ? mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
        ::close(fd);
        if (m == MAP_FAILED) return false;
        maps_.emplace_back(m, (size_t)st.st_size);
        return a->parse_view((const uint8_t*)m + 32, h[3], error);
    };
    if (cache && mapped()) return (archives_[name] = std::move(a)).get();
    std::vector<uint8_t> b;
    if (!romfs->read("Shader/" + file, b, &error)) return nullptr;
    if (cache) {
        std::filesystem::create_directories(cache_dir);
        const uint64_t h[4] = {magic, (uint64_t)src.st_size, (uint64_t)src.st_mtim.tv_sec * 1000000000ull + src.st_mtim.tv_nsec, b.size()};
        const std::string tmp = raw + ".tmp";
        if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
            const bool ok = std::fwrite(h, 1, 32, f) == 32 && std::fwrite(b.data(), 1, b.size(), f) == b.size();
            if (std::fclose(f) == 0 && ok) std::rename(tmp.c_str(), raw.c_str());
        }
    }
    if (!a->parse(std::move(b), error)) return nullptr;
    return (archives_[name] = std::move(a)).get();
}

Assets::~Assets() {
    archives_.clear();
    for (auto& [p, n] : maps_) munmap(p, n);
}

const Sharcb* Assets::sharcb(const std::string& sarc_rel, const std::string& member, std::string& error) {
    const std::string key = sarc_rel + "::" + member;
    if (auto it = sharcbs_.find(key); it != sharcbs_.end()) return it->second.get();
    std::vector<uint8_t> sarc;
    std::vector<SarcEntry> es;
    if (!romfs->read(sarc_rel, sarc, &error)) return nullptr;
    if (!sarc_entries(sarc, es)) return error = sarc_rel + ": not a SARC", nullptr;
    for (const SarcEntry& e : es)
        if (e.name == member || (e.name.size() > member.size() && e.name.compare(e.name.size() - member.size() - 1, std::string::npos, "/" + member) == 0)) {
            auto s = std::make_unique<Sharcb>();
            if (!s->parse(std::vector<uint8_t>(sarc.begin() + e.offset, sarc.begin() + e.offset + e.size), error)) return error = member + ": " + error, nullptr;
            return (sharcbs_[key] = std::move(s)).get();
        }
    return error = sarc_rel + ": no member " + member, nullptr;
}

bool Assets::sarc_member(const std::string& sarc_rel, const std::string& member, std::vector<uint8_t>& out, std::string& error) const {
    std::vector<uint8_t> sarc;
    std::vector<SarcEntry> es;
    if (!romfs->read(sarc_rel, sarc, &error)) return false;
    if (!sarc_entries(sarc, es)) return error = sarc_rel + ": not a SARC", false;
    for (const SarcEntry& e : es)
        if (e.name == member || (e.name.size() > member.size() && e.name.compare(e.name.size() - member.size() - 1, std::string::npos, "/" + member) == 0)) {
            if ((size_t)e.offset + e.size > sarc.size()) return error = member + ": past its SARC", false;
            out.assign(sarc.begin() + e.offset, sarc.begin() + e.offset + e.size);
            return true;
        }
    return error = sarc_rel + ": no member " + member, false;
}

bool Assets::bfres(const std::string& rel, Bfres& out, std::string& error) const {
    std::vector<uint8_t> b;
    return romfs->read(rel, b, &error) && out.parse(std::move(b), &ext, error);
}

}  // namespace hr
