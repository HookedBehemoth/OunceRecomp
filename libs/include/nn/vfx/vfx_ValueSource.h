#pragma once

#include <string_view>

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_ParticleAttribute.h"

namespace nn::vfx {

// A list in an effect file: its items are a number of bytes apart
template <typename T>
struct ResourceList {
    const u8* pItems = nullptr;
    s32 count = 0;
    s32 stride = 0;

    const T& operator[](s32 index) const {
        return *reinterpret_cast<const T*>(pItems + static_cast<s64>(stride) * index);
    }
};

// Finds an effect's values by name ("Module/Channel"). The result stays null when there is none.
enum class FindResult : u8 {
    Found = 0,
    NotFound = 1,
    WrongType = 2,
    WrongKind = 3,
};

class ValueSource {
public:
    virtual FindResult FindFloat(const f32** ppOut, std::string_view name) { return FindResult::NotFound; }
    virtual FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
        return FindResult::NotFound;
    }
    virtual FindResult FindInt(const s32** ppOut, std::string_view name) { return FindResult::NotFound; }
    virtual FindResult FindBool(const u8** ppOut, std::string_view name) { return FindResult::NotFound; }
    virtual FindResult FindWritableFloat(f32** ppOut, std::string_view name) { return FindResult::NotFound; }
    // A value that each particle has
    virtual FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
        return FindResult::NotFound;
    }
    virtual FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
        return FindResult::NotFound;
    }

protected:
    ~ValueSource() = default;
};

}  // namespace nn::vfx
