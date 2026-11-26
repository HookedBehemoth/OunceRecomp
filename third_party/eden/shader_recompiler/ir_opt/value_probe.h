// SPDX-License-Identifier: GPL-3.0-or-later
// (fork) A diagnosis, the shader value probe: up to three IR values of a fragment stage written to colour target 0 in
// place of the stage's own target-0 result: one value as (v, v, v, 1), two or three as (v0, v1, v2 or 0, 1). A value is
// named by its number as IR::DumpProgram prints it (%N, the program as TranslateProgram returns it) and, as a check, its
// opcode's name: a number whose instruction has another opcode leaves the stage unprobed (the two translations differ).
// hr: HR_FSPROBE; the game path: debug.fsprobe. A U32 value is written as its bits (BitCastF32U32). The other targets
// keep their writes. Where a value's block does not run, its channel is left unwritten. The probed colour feeds every
// pass that reads the target after it, the game's exposure readbacks among them: a probed game run's later frames
// differ (the probed values themselves do not, unless they depend on those readbacks).
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"

namespace Shader::Optimization {

/// A probed value: its number and its opcode's name
using ProbeValue = std::pair<size_t, std::string>;

/// The probe's spec, "<fs key hex>:<N>=<opcode>[,<N>=<opcode>[,<N>=<opcode>]]" (e.g. "bb11f9d6749332bf:537=FPAdd32");
/// false: not one
inline bool ParseValueProbe(std::string_view spec, u64& key, std::vector<ProbeValue>& values) {
    const size_t colon = spec.find(':');
    if (colon == std::string_view::npos) return false;
    values.clear();
    try {
        key = std::stoull(std::string{spec.substr(0, colon)}, nullptr, 16);
        std::string_view rest = spec.substr(colon + 1);
        while (!rest.empty()) {
            const size_t comma = rest.find(',');
            const std::string_view one = rest.substr(0, comma);
            const size_t eq = one.find('=');
            if (eq == std::string_view::npos || eq + 1 == one.size()) return false;
            values.emplace_back(std::stoull(std::string{one.substr(0, eq)}), std::string{one.substr(eq + 1)});
            rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        }
    } catch (...) {
        return false;
    }
    size_t probed = 0;
    for (const auto& v : values) probed += v.second != "Keep";
    return !values.empty() && probed <= 3;
}

/// Applies the probe; returns what it did (a line for the log), or why it did not ("not probed: ...")
inline std::string ApplyValueProbe(IR::Program& program, const std::vector<ProbeValue>& values) {
    if (program.stage != Stage::Fragment) return "not probed: not a fragment stage";
    // ("0=Keep" in the spec: the stage's discards (DemoteToHelperInvocation) go, so every fragment the
    // rasteriser makes writes; with no other value, the stage's own writes stay)
    std::vector<ProbeValue> probe;
    bool keep = false;
    for (const auto& v : values) (v.second == "Keep" ? (void)(keep = true) : probe.push_back(v));
    std::string kept;
    if (keep) {
        size_t n = 0;
        for (IR::Block* block : program.blocks) {
            auto& list = block->Instructions();
            for (auto it = list.begin(); it != list.end();) {
                if (it->GetOpcode() == IR::Opcode::DemoteToHelperInvocation) {
                    it->Invalidate();
                    it = list.erase(it);
                    ++n;
                } else {
                    ++it;
                }
            }
        }
        kept = std::to_string(n) + " discards removed";
        if (probe.empty()) return "probed: " + kept;
        kept = ", " + kept;
    }
    if (probe.empty() || probe.size() > 3) return "not probed: not one to three values";
    // (the numbering IR::DumpProgram / DumpBlock use: the blocks first, then each instruction at its first mention,
    // its own result (non-void) and then its arguments')
    size_t index = program.blocks.size();
    std::map<const IR::Inst*, size_t> number;
    const auto num = [&](const IR::Inst* inst) {
        const auto [it, inserted] = number.emplace(inst, index + 1);
        if (inserted) ++index;
        return it->second;
    };
    std::map<size_t, std::pair<IR::Block*, IR::Inst*>> by_number;
    for (IR::Block* block : program.blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            if (IR::TypeOf(inst.GetOpcode()) != IR::Type::Void) by_number.emplace(num(&inst), std::make_pair(block, &inst));
            for (size_t a = 0; a < inst.NumArgs(); ++a) {
                const IR::Value arg = inst.Arg(a);
                if (!arg.IsEmpty() && (!arg.IsImmediate() || arg.IsIdentity())) num(arg.Inst());
            }
        }
    }
    std::vector<std::pair<IR::Block*, IR::Inst*>> found;
    std::string what;
    for (const auto& [value, opcode] : probe) {
        const auto it = by_number.find(value);
        if (it == by_number.end()) return "not probed: no value %" + std::to_string(value);
        const IR::Opcode op = it->second.second->GetOpcode();
        const std::string_view name = IR::NameOf(op);
        if (name != opcode) return "not probed: %" + std::to_string(value) + " is " + std::string{name} + ", not " + opcode;
        if (IR::TypeOf(op) != IR::Type::F32 && IR::TypeOf(op) != IR::Type::U32)
            return "not probed: %" + std::to_string(value) + " is not a 32-bit value";
        found.push_back(it->second);
        what += (what.empty() ? "%" : ", %") + std::to_string(value) + " (" + std::string{name} + ")";
    }
    // (the stage's own target-0 writes go)
    size_t removed = 0;
    for (IR::Block* block : program.blocks) {
        auto& list = block->Instructions();
        for (auto it = list.begin(); it != list.end();) {
            if (it->GetOpcode() == IR::Opcode::SetFragColor && it->Arg(0).IsImmediate() && it->Arg(0).U32() == 0) {
                it->Invalidate();
                it = list.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
    }
    // (each value's writes right after it; after its block's phis when it is one)
    for (size_t i = 0; i < found.size(); ++i) {
        auto [where, target] = found[i];
        auto at = std::next(where->Instructions().iterator_to(*target));
        while (at != where->Instructions().end() && at->GetOpcode() == IR::Opcode::Phi) ++at;
        IR::IREmitter ir{*where, at};
        const IR::F32 v = IR::TypeOf(target->GetOpcode()) == IR::Type::F32 ? IR::F32{IR::Value{target}}
                                                                           : ir.BitCast<IR::F32>(IR::U32{IR::Value{target}});
        if (found.size() == 1) {
            for (u32 c = 0; c < 3; ++c) ir.SetFragColor(0, c, v);
        } else {
            ir.SetFragColor(0, static_cast<u32>(i), v);
        }
    }
    {   // (the channels no value writes, at the program's entry)
        IR::Block& entry = *program.blocks.front();
        auto at = entry.Instructions().begin();
        while (at != entry.Instructions().end() && at->GetOpcode() == IR::Opcode::Phi) ++at;
        IR::IREmitter ir{entry, at};
        if (found.size() == 2) ir.SetFragColor(0, 2, ir.Imm32(0.0f));
        ir.SetFragColor(0, 3, ir.Imm32(1.0f));
    }
    program.info.stores_frag_color[0] = true;
    return "probed: " + what + " to colour target 0, " + std::to_string(removed) + " own writes removed" + kept;
}

}  // namespace Shader::Optimization
