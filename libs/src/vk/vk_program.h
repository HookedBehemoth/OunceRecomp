// The engine's programs (libs/include/vk/gpu_object_api.h): the stages' code as its maker gave it, and what the translators
// keep of them (vk_shader.cpp's and vk_compute.cpp's slots).
//
// A program is counted. Its owner holds it until ReleaseProgram; so does each list state that has it bound, each
// packet and capture that names it, and each job that reads its code. The last holder frees it. The stages' code is the
// game's memory: the game frees it after the program, so a job that finds its program released does not read it.
#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

#include "gpu_object_api.h"

namespace hsd {
struct GraphicsSlot;   // (vk_shader.cpp)
struct ComputeSlot;    // (vk_compute.cpp)
}

struct vk::Program {
    std::atomic<int32_t> refs{1};
    std::atomic<bool> released{false};   // (by its owner: its code may be gone)
    uint64_t serial = 0;   // (its number among the run's programs, from 1: logs and captures)
    uint32_t nstage = 0;
    nn::gfx::ShaderStageCode stages[6]{};
    std::atomic<hsd::GraphicsSlot*> graphics{nullptr};   // (made with the program, or by its first draw)
    std::atomic<hsd::ComputeSlot*> compute{nullptr};
};

namespace hsd {

void program_free(vk::Program* p);
/// Since the start
void program_counts(int64_t* made, int64_t* released, int64_t* freed);
inline void program_unref(vk::Program* p) {
    if (p->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) program_free(p);
}

/// A holder of a program (or of none)
class ProgramRef {
public:
    ProgramRef() = default;
    explicit ProgramRef(vk::Program* p) : p_{p} {
        if (p_) p_->refs.fetch_add(1, std::memory_order_relaxed);
    }
    ProgramRef(const ProgramRef& o) : ProgramRef(o.p_) {}
    ProgramRef(ProgramRef&& o) noexcept : p_{std::exchange(o.p_, nullptr)} {}
    ProgramRef& operator=(ProgramRef o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~ProgramRef() {
        if (p_) program_unref(p_);
    }
    /// Holds p from now on; false when it held it already (no count is touched)
    bool set(vk::Program* p) {
        if (p == p_) return false;
        *this = ProgramRef(p);
        return true;
    }
    vk::Program* get() const { return p_; }
    vk::Program* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

private:
    vk::Program* p_ = nullptr;
};

inline uint64_t program_serial(const ProgramRef& p) { return p ? p->serial : 0; }

}  // namespace hsd
