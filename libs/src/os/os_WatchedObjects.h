#pragma once

#include <algorithm>
#include <vector>

#include "nn/types.h"

namespace nn::os::detail {

/// The objects that linked holders watch, and how many watch each. By address, not in the object: one is initialized again,
/// and its memory used for another, while holders still link it; to unlink one never looks at its object
class WatchedObjects {
public:
    void Add(u64 object) {
        if (object == 0) return;
        if (Row* pRow = Find(object)) ++pRow->count;
        else m_Rows.push_back({object, 1});
    }
    void Remove(u64 object) {
        Row* pRow = Find(object);
        if (!pRow || --pRow->count > 0) return;
        *pRow = m_Rows.back();
        m_Rows.pop_back();
    }
    bool Has(u64 object) { return Find(object) != nullptr; }

private:
    struct Row {
        u64 object;
        s32 count;
    };
    Row* Find(u64 object) {
        const auto at = std::ranges::find(m_Rows, object, &Row::object);
        return at != m_Rows.end() ? &*at : nullptr;
    }
    std::vector<Row> m_Rows;
};

}  // namespace nn::os::detail
