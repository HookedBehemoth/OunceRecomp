#include "tera/tera_Height.h"

namespace tera {

void HeightBounds::ReleaseRangeJob(RangeJobArgs& job) {
    if (RangeJobOwner* owner = job.owner) {
        if (owner->pool == nullptr) {
            delete owner;
        } else {
            owner->~RangeJobOwner();
            owner->pool->Free(owner);
        }
    }
    job.base = 0;
    job.pending = 0;
    job.owner = nullptr;
}

}  // namespace tera
