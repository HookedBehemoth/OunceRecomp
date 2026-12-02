// Compares gsys::CalcResourceNameHash with the engine's util_hash_murmur64a_cstr from emu.py.
// Build and run: LIBS=1 hr/port/tests/run.sh name_hash [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ResourceName.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (gsys::CalcResourceNameHash(&at<const char>(k.a[0]), &at<const char>(k.a[1])) != k.result) fail("the hash");
    });
}
