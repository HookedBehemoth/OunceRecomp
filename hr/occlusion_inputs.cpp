#include "occlusion_inputs.h"

#include <cstring>

#include "guest_objects.h"

namespace hr {

bool parse_occlusion(const GuestObjects* go, OcclusionInputs& out, std::string& why) {
    out.valid = false;
    if (!go) return why = "no guest objects", false;
    const auto recs = go->records(GuestTag::kOcclusion);
    if (recs.empty()) return why = "no occlusion record", false;
    const std::vector<uint8_t>& b = recs.back()->bytes;
    if (b.size() < sizeof(OcclusionRecHead)) return why = "a short occlusion record", false;
    std::memcpy(&out.head, b.data(), sizeof out.head);
    const OcclusionRecHead& h = out.head;
    size_t at = sizeof h;
    const uint32_t nq = h.have_queries ? h.q_count : 0;
    if (b.size() < at + nq * sizeof(OcclusionRecQuery)) return why = "a short occlusion record (queries)", false;
    out.queries.resize(nq);
    if (nq) std::memcpy(out.queries.data(), b.data() + at, nq * sizeof(OcclusionRecQuery));
    at += nq * sizeof(OcclusionRecQuery);
    const OcclusionRecUobj* u[5] = {&h.view, &h.work, &h.slot, &h.objects, &h.view_block};
    std::vector<uint8_t>* v[5] = {&out.view, &out.work, &out.slot, &out.objects, &out.view_block};
    for (int k = 0; k < 5; k++) {
        const size_t n = u[k]->copy_bytes;
        if (b.size() < at + n) return why = "a short occlusion record (blocks)", false;
        v[k]->assign(b.begin() + (ptrdiff_t)at, b.begin() + (ptrdiff_t)(at + n));
        at += n;
    }
    out.valid = true;
    return true;
}

}  // namespace hr
