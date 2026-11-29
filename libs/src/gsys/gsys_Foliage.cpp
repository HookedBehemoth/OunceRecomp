#include "gsys/gsys_Foliage.h"

#include <cstring>

#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

u32 NextProbeSlot(u32 i, u32 cap) {
    return static_cast<s32>(i + 1u) >= static_cast<s32>(cap) ? 0u : i + 1u;
}

u32 SelectedGatherSlot(const FoliageGatherList& list) {
    return list.current < list.ringCount ? list.current : 0u;
}

bool KindHasUnits(const FoliageScene& scn, u32 kind) {
    const FoliageUnitRecord& dyn = scn.units[0][kind];
    const FoliageUnitRecord& file = scn.units[1][kind];
    return ((dyn.flags & 1u) != 0 && dyn.count != 0) || ((file.flags & 1u) != 0 && file.count != 0);
}

}  // namespace

u32 CalcMurmur3_32(const char* pStr, u32 seed) {
    if (!pStr) return seed;
    const auto* p = reinterpret_cast<const u8*>(pStr);
    const u32 len = static_cast<u32>(std::strlen(pStr));
    auto mix = [](u32 k) -> u32 {
        k *= 0xcc9e2d51u;
        k = (k << 15) | (k >> 17);
        return k * 0x1b873593u;
    };

    u32 h = seed;
    u32 i = 0;
    for (; i + 4u <= len; i += 4u) {
        const u32 k = static_cast<u32>(p[i]) | (static_cast<u32>(p[i + 1]) << 8) | (static_cast<u32>(p[i + 2]) << 16) |
                      (static_cast<u32>(p[i + 3]) << 24);
        h ^= mix(k);
        h = ((h << 13) | (h >> 19)) * 5u + 0xe6546b64u;
    }

    const u32 rest = len - i;
    if (rest != 0) {
        u32 k = p[i];
        if (rest >= 2u) k |= static_cast<u32>(p[i + 1]) << 8;
        if (rest >= 3u) k |= static_cast<u32>(p[i + 2]) << 16;
        h ^= mix(k);
    }

    h ^= len;
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    return h ^ (h >> 16);
}

usize ExtractFoliageParamPathStem(const char* pPath, char* pOut, usize outCapacity) {
    if (!pOut || outCapacity == 0) return 0;
    pOut[0] = '\0';
    if (!pPath) return 0;

    char scratch[0x100];
    usize len = std::strlen(pPath);
    if (len >= sizeof(scratch)) len = sizeof(scratch) - 1;
    nn::util::CopyMemory(scratch, pPath, len);
    scratch[len] = '\0';

    u32 dots = 0;
    const char* pStart = scratch;
    for (usize n = len; n >= 1; --n) {
        const usize at = n - 1;
        const char c = scratch[at];
        if (c == '.') {
            ++dots;
            if (dots <= 2u) scratch[at] = '\0';
        } else if (c == '/') {
            pStart = scratch + at + 1;
            break;
        }
    }

    usize stemLen = std::strlen(pStart);
    if (stemLen >= outCapacity) stemLen = outCapacity - 1;
    nn::util::CopyMemory(pOut, pStart, stemLen);
    pOut[stemLen] = '\0';
    return stemLen;
}

void FoliageParamIdMap::Clear() {
    if (pSlots && capacity > 0) {
        for (u32 i = 0; i < capacity; ++i) {
            pSlots[i] = {0u, 0u};
        }
    }
    used = 0;
}

void FoliageParamIdMap::Insert(u32 key) {
    if (key == 0 || !pSlots || capacity == 0) return;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == 0) {
            pSlots[i] = {key, 0u};
            ++used;
            return;
        }
        if (k == key) return;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
}

void FoliageParamIdMap::Set(u32 key, u32 value) {
    if (key == 0 || !pSlots || capacity == 0) return;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == key) {
            pSlots[i].value = value;
            return;
        }
        if (k == 0) return;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
}

s32 FoliageParamIdMap::Find(u32 key) const {
    if (key == 0 || !pSlots || capacity == 0) return -1;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == key) return static_cast<s32>(pSlots[i].value);
        if (k == 0) return -1;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
    return -1;
}

s32 FoliageParamIdMap::LookupByPath(const char* pPath) const {
    if (!pPath || pPath[0] == '\0') return -1;
    char stem[0x100];
    ExtractFoliageParamPathStem(pPath, stem, sizeof(stem));
    return Find(CalcMurmur3_32(stem, 0u));
}

u32 FlipFoliageGatherList(FoliageGatherList& list) {
    if (list.ringCount >= 2u) list.current = 1u - list.current;
    return SelectedGatherSlot(list);
}

void ResetFoliageGatherListCounts(FoliageGatherList& list) {
    if (!list.pRing || list.ringCount == 0) return;
    GatherBlock& blk = list.pRing[SelectedGatherSlot(list)];
    if (!blk.pData || !blk.pMembers) return;

    static constexpr u32 kMembers[] = {0, 2, 3, 6, 7, 8, 9, 10, 11};
    const u32 zero = 0u;
    for (u32 m : kMembers) {
        if (m < blk.memberCount) {
            nn::util::CopyMemory(blk.pData + blk.pMembers[m].offset, &zero, sizeof(zero));
        }
    }
    if (list.flag == 1u) {
        if (1u < blk.memberCount) nn::util::CopyMemory(blk.pData + blk.pMembers[1].offset, &zero, sizeof(zero));
        if (4u < blk.memberCount) nn::util::CopyMemory(blk.pData + blk.pMembers[4].offset, &zero, sizeof(zero));
    }
}

s32 ChooseFoliageMeshPlacements(const FoliageSystem& sys,
                                const FoliageCullContext& ctx,
                                MeshPlacementChoice* pOut,
                                s32 maxOut) {
    if (!pOut || maxOut <= 0) return 0;
    if (sys.placementDisabled) return 0;
    if ((sys.flags & FoliageSystemFlag::kDrawListsOff) != 0) return 0;
    if (!ctx.pScene || !sys.pPrograms || !sys.pPrograms->ppPrograms || sys.pPrograms->count == 0) return 0;

    const FoliageScene& scn = *ctx.pScene;
    if ((scn.state & FoliageSceneState::kReady) == 0) return 0;
    const bool specialOn = ctx.specialMode != FoliageSpecialModeOff;
    s32 outCount = 0;

    for (u32 step = 0; step < 2u; ++step) {
        const bool first = (step == 0u);

        // Turf
        if ((sys.flags & FoliageSystemFlag::kTurfOff) == 0 && scn.grids[3].loaded == 1u) {
            const FoliageProgramTable& table = *sys.pPrograms;
            const FoliageShaderProgram* pProg = table.ppPrograms[table.count > 2u ? 2u : 0u];
            const u32 vfocBits = ctx.flags & FoliageCullFlag::kTurfVfocMask;
            const FoliageProgramVariationSet& vs = *pProg->pSet;
            u32 idx = step * GetFoliageOptionStride(vs, 0u);
            if (vfocBits == FoliageCullFlag::kTurfVfocOn) idx += GetFoliageOptionStride(vs, 2u);
            if (specialOn) idx += GetFoliageOptionStride(vs, 3u);
            const FoliageShaderProgram* pVar = SelectFoliageVariation(vs, idx);
            const bool occ = (step == 0u) && (vfocBits == FoliageCullFlag::kTurfVfocOn);
            if (outCount < maxOut) {
                pOut[outCount++] = {MeshPlacementGroup::Turf, step, pVar, idx, occ, occ ? "TurfTemp" : nullptr};
            }
        }

        // Leaf groups 0..3
        for (u32 g = 0; g < 4u; ++g) {
            const u16 f = sys.flags;
            u32 ft = 0;
            MeshPlacementGroup group = MeshPlacementGroup::Undergrowth4;
            const char* pLabel = nullptr;

            if (g <= 1u) {
                if ((f & (g == 0u ? FoliageSystemFlag::kUndergrowth4LeafOff : FoliageSystemFlag::kUndergrowth8LeafOff)) != 0)
                    continue;
                if ((f & FoliageSystemFlag::kGridLeafOff) != 0) continue;
                if (scn.grids[g].loaded != 1u) continue;
                ft = g;
                group = g == 0u ? MeshPlacementGroup::Undergrowth4 : MeshPlacementGroup::Undergrowth8;
                pLabel = "GridLeafMesh";
            } else if (g == 2u) {
                if ((f & FoliageSystemFlag::kOrnamentOff) != 0) continue;
                if (first || (f & FoliageSystemFlag::kOrnamentLeafOff) != 0) continue;
                if (!KindHasUnits(scn, 1u)) continue;
                ft = 2u;
                group = MeshPlacementGroup::Ornament;
                pLabel = "BancLeafMesh(Ornament)";
            } else {
                if ((f & FoliageSystemFlag::kLowTreeLeafOffMask) != 0) continue;
                if (!KindHasUnits(scn, 0u)) continue;
                ft = 3u;
                group = MeshPlacementGroup::LowTree;
                pLabel = "BancLeafMesh(LowTree)";
            }

            const FoliageProgramTable& table = *sys.pPrograms;
            const FoliageShaderProgram* pProg = table.ppPrograms[table.count > 3u ? 3u : 0u];
            const u32 vfocBits = ctx.flags & FoliageCullFlag::kLeafVfocMask;
            const FoliageProgramVariationSet& vs = *pProg->pSet;
            u32 idx = step * GetFoliageOptionStride(vs, 0u) + ft * GetFoliageOptionStride(vs, 1u);
            if (vfocBits == FoliageCullFlag::kLeafVfocOn) idx += GetFoliageOptionStride(vs, 2u);
            if (specialOn) idx += GetFoliageOptionStride(vs, 4u);
            const FoliageShaderProgram* pVar = SelectFoliageVariation(vs, idx);
            const bool occ = (vfocBits == FoliageCullFlag::kLeafVfocOn) &&
                             (group == MeshPlacementGroup::Ornament || step == 0u);
            if (outCount < maxOut) {
                pOut[outCount++] = {group, step, pVar, idx, occ, occ ? pLabel : nullptr};
            }
        }
    }

    return outCount;
}

u32 CalcFoliageBlockBarrierBits(u32 secondWord) {
    if ((secondWord & 2u) != 0) return 0x28u | (secondWord & 1u);
    return (secondWord & 1u) != 0 ? 0x21u : 0u;
}

u64 CalcFoliageBlockCopyAddress(u64 gpuAddress, u32 memberSize, u16 elementCount, u8 copiesByte, u32 alignment) {
    const u32 a = alignment != 0 ? alignment : 1u;
    const u32 aligned = (memberSize + a - 1u) & ~(a - 1u);
    const u32 copy = static_cast<u32>(copiesByte) >> 4;
    const u32 perCopy = static_cast<u32>(elementCount) * copy;
    return gpuAddress + static_cast<u64>(perCopy) * static_cast<u64>(aligned);
}

FoliageTaskBlockLayout CalcFoliageTaskBlockLayout(u32 n, s32 sWords, s32 bBytes, bool strideCol3) {
    FoliageTaskBlockLayout out{};
    u32 idx = 0u;
    auto add = [&](u32 count, u32 words, u8 type, u32 align) {
        out.size = (out.size + align - 1u) & (0u - align);
        out.members[idx++] = {out.size, type};
        out.size += words * count * 4u;
        if (idx == FoliageTaskBlockMemberCount) out.size = (out.size + 0x3fu) & ~0x3fu;
    };
    auto round4 = [](u32 x) -> u32 { return ((x - 1u) & ~3u) + 4u; };

    const u32 w = strideCol3 ? 1u : 4u;
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(4u, w, 2u, w * 4u);
    add(0x200u, w, 2u, w * 4u);
    add(n, 0x10u, 0x14u, 4u);
    add(round4(n), w, 2u, w * 4u);
    add(round4(static_cast<u32>(sWords)), w, 2u, w * 4u);
    add(round4((static_cast<u32>(bBytes) + 3u) >> 2), w, 2u, w * 4u);
    return out;
}

bool ParseFoliagePlacementHeader(const u8* pFile, usize fileSize, FoliagePlacementHeader& out) {
    out = {};
    if (!pFile || fileSize < 0x10u) return false;
    nn::util::CopyMemory(&out.kindCount, pFile + 0u, 4u);
    nn::util::CopyMemory(&out.instanceCount, pFile + 4u, 4u);
    nn::util::CopyMemory(&out.version, pFile + 8u, 4u);
    if (out.version >= 2u) {
        if (fileSize < 0x20u) return false;
        nn::util::CopyMemory(&out.bBytes, pFile + 0x10u, 4u);
        nn::util::CopyMemory(&out.sWords, pFile + 0x14u, 4u);
        out.payloadOffset = 0x20u;
    } else {
        out.bBytes = 1u;
        out.sWords = 1u;
        out.payloadOffset = 0x10u;
    }
    return true;
}

void FillFoliageTaskBlock(const u8* pFile,
                          const FoliagePlacementHeader& header,
                          const FoliageTaskBlockLayout& layout,
                          bool strideCol3,
                          const FoliageParamIdMap& paramMap,
                          u8* pOutData) {
    if (!pFile || !pOutData) return;

    static constexpr u8 kElementStrides[0x50] = {
        0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
        0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
        0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
        0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
        0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    };

    auto memberStride = [&](u32 m) -> u32 {
        const u8 type = layout.members[m].type;
        return kElementStrides[static_cast<usize>(type) * 4u + (strideCol3 ? 3u : 2u)];
    };
    auto writeU32 = [](u8* pDst, u32 v) { nn::util::CopyMemory(pDst, &v, 4u); };
    auto writeWordsStrided = [&](u32 member, const u8* pSrc, u32 wordCount) {
        u8* pDst = pOutData + layout.members[member].offset;
        const u32 stride = memberStride(member);
        if (wordCount == 1u || stride == 1u) {
            nn::util::CopyMemory(pDst, pSrc, static_cast<usize>(wordCount) * 4u);
        } else {
            for (u32 i = 0; i < wordCount; ++i) {
                nn::util::CopyMemory(pDst, pSrc + static_cast<usize>(i) * 4u, 4u);
                pDst += static_cast<usize>(stride) * 4u;
            }
        }
    };

    const bool v2 = header.version >= 2u;
    writeU32(pOutData + layout.members[1].offset, v2 ? 1u : 0u);
    writeU32(pOutData + layout.members[0].offset, header.instanceCount);

    const u8* pSrc = pFile + header.payloadOffset;
    if (header.kindCount != 0u) {
        const u32 names = (header.kindCount - 1u < 0x1ffu ? header.kindCount - 1u : 0x1ffu) + 1u;
        const u32 s5 = memberStride(5u);
        for (u32 i = 0; i < names; ++i) {
            const char* pName = reinterpret_cast<const char*>(pSrc + 1);
            const s32 id = paramMap.LookupByPath(pName);
            pSrc += 0x100u;
            const u32 value = id < 0 ? 0u : static_cast<u32>(id);
            writeU32(pOutData + layout.members[5].offset + static_cast<usize>(i * s5) * 4u, value);
        }
    }

    const usize recordBytes = static_cast<usize>(header.instanceCount) << 6;
    nn::util::CopyMemory(pOutData + layout.members[6].offset, pSrc, recordBytes);
    if (v2) {
        pSrc += recordBytes;
        if (header.instanceCount != 0u) {
            writeWordsStrided(7u, pSrc, header.instanceCount);
        }
        pSrc += static_cast<usize>(header.instanceCount) << 2;
        if (header.sWords != 0u) {
            writeWordsStrided(8u, pSrc, header.sWords);
            pSrc += static_cast<usize>(header.sWords) << 2;
        }
        if (header.bBytes != 0u) {
            const u32 words = ((header.bBytes - 1u) >> 2) + 1u;
            writeWordsStrided(9u, pSrc, words);
        }
    }
}

const char* GetFoliagePlacementKindName(u32 kind) {
    if (kind == 0u) return "LowTree";
    if (kind == 1u) return "Ornament";
    return "";
}

usize FormatFoliageUnitPlacementPath(u32 kind, const char* pFolder, const char* pBanc, char* pOut, usize outCapacity) {
    if (!pOut || outCapacity == 0u) return 0u;
    const usize limit = outCapacity - 1u < 0xffu ? outCapacity - 1u : 0xffu;
    usize pos = 0u;
    auto append = [&](const char* pStr) {
        if (!pStr) return;
        for (; *pStr != '\0' && pos < limit; ++pStr) pOut[pos++] = *pStr;
    };
    append("Foliage/Placement/");
    append(pFolder);
    append("/");
    append(pBanc);
    append(".");
    append(GetFoliagePlacementKindName(kind));
    append(".flnt");
    pOut[pos] = '\0';
    return pos;
}

}  // namespace gsys
