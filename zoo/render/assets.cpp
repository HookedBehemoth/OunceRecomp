// The game's files (assets.h).
#include "assets.h"

#include <filesystem>

namespace hr {

bool Assets::open(const std::string& root, const std::string& store_dir, std::string& error) {
    romfs = std::make_unique<Romfs>(root);
    if (!romfs->ok()) return error = romfs->error(), false;
    std::vector<uint8_t> b;
    Bfres strings;
    if (!romfs->read("Shader/ExternalBinaryString.bfres.zs", b, &error) || !strings.parse(std::move(b), nullptr, error) ||
        !strings.external_strings(ext))
        return error = "external strings: " + error, false;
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
    std::vector<uint8_t> b;
    auto a = std::make_unique<Bfsha>();
    if (!romfs->read("Shader/" + file, b, &error) || !a->parse(std::move(b), error)) return nullptr;
    return (archives_[name] = std::move(a)).get();
}

bool Assets::bfres(const std::string& rel, Bfres& out, std::string& error) const {
    std::vector<uint8_t> b;
    return romfs->read(rel, b, &error) && out.parse(std::move(b), &ext, error);
}

}  // namespace hr
