// The game's files the renderer reads, opened once: the romfs (with its zstd dictionaries), the external strings the
// BFRES files name, the shader archives (parsed on first use and kept: Model.bfsha is 320 MB) and the prepared texture
// store.
#pragma once

#include <map>
#include <memory>
#include <string>

#include "bfres.h"
#include "bfsha.h"
#include "romfs.h"
#include "sharcb.h"
#include "texstore.h"

namespace hr {

class Assets {
public:
    /// romfs: the dump's romfs folder; store: the prepared texture store's folder
    bool open(const std::string& romfs, const std::string& store, std::string& error);
    /// A folder where the shader archives are kept decompressed (mapped instead of decompressed again; empty: none)
    std::string cache_dir;
    ~Assets();
    /// The shader archive by its assign name (e.g. "Model": romfs/Shader/Model.*.bfsha.zs); null: none (error says why)
    const Bfsha* archive(const std::string& name, std::string& error);
    /// An agl shader archive inside a SARC under the romfs (parsed on first use and kept)
    const Sharcb* sharcb(const std::string& sarc_rel, const std::string& member, std::string& error);
    /// A member of a SARC under the romfs, its bytes (e.g. agl_resource's agl_ndsr_vr.pck)
    bool sarc_member(const std::string& sarc_rel, const std::string& member, std::vector<uint8_t>& out, std::string& error) const;
    /// A BFRES under the romfs, parsed
    bool bfres(const std::string& rel, Bfres& out, std::string& error) const;

    /// The texture unification table (romfs System/Gfx/UnifyTex.*.byml): a texture name the game does not ship -> the
    /// shipped texture with the same content. Empty when the file is missing
    std::map<std::string, std::string> unify_tex;
    std::unique_ptr<Romfs> romfs;
    ExternalStrings ext;
    TexStore store;

private:
    std::map<std::string, std::unique_ptr<Bfsha>> archives_;
    std::map<std::string, std::unique_ptr<Sharcb>> sharcbs_;
    std::vector<std::pair<void*, size_t>> maps_;
};

}  // namespace hr
