/* renderer/api/nvn_pool_role.h's nvn_pool_classify: the class every NVN flags x role combination the games make gets, and
   the combinations no rule covers (fatal in the back end). Every flags word of the 10 NVN bits is run under every role:
   a class comes out exactly when the rules below say so. */
#include "nvn_pool_role.h"
#include <stdio.h>
#include <stdlib.h>

static int fails;
static void expect(uint32_t flags, int role, int want) {
    const char *why = NULL;
    const int got = nvn_pool_classify(flags, role, &why);
    if (got != want) {
        fprintf(stderr, "FAIL: flags %#x role %d: %s, want %s (%s)\n", flags, role, nvn_pool_class_names[got],
                nvn_pool_class_names[want], why ? why : "");
        fails++;
    }
    if (got == NVN_POOL_CLASS_INVALID && (!why || !*why)) {
        fprintf(stderr, "FAIL: flags %#x role %d: invalid without a reason\n", flags, role);
        fails++;
    }
}

/* the rules, written out apart from the header's switch */
static int model(uint32_t f, int role) {
    const uint32_t cpu = f & 7, gpu = f & 0x38;
    if (f & ~0x3ffu || (f & 0x200)) return NVN_POOL_CLASS_INVALID;
    if ((cpu != 1 && cpu != 2 && cpu != 4) || (gpu != 8 && gpu != 0x10 && gpu != 0x20)) return NVN_POOL_CLASS_INVALID;
    switch (role) {
    case NVN_POOL_ROLE_HOST: case NVN_POOL_ROLE_IMAGES: return NVN_POOL_CLASS_HOST_ONLY;
    case NVN_POOL_ROLE_HEAP: case NVN_POOL_ROLE_DYNAMIC:
        if (f & 0x100) return NVN_POOL_CLASS_HOST_ONLY;
        if (f & 0x40) return NVN_POOL_CLASS_INVALID;
        if (gpu == 8) return NVN_POOL_CLASS_HOST_ONLY;
        if (cpu == 1) return NVN_POOL_CLASS_VRAM;
        return cpu == 4 || gpu == 0x10 ? NVN_POOL_CLASS_HOST_CACHED : NVN_POOL_CLASS_MAPPED;
    case NVN_POOL_ROLE_GPU_INPUT: case NVN_POOL_ROLE_SHARED:
        if (f & 0x100) return NVN_POOL_CLASS_INVALID;
        if (gpu == 8) return NVN_POOL_CLASS_HOST_ONLY;
        if (cpu == 1) return NVN_POOL_CLASS_VRAM;
        return role == NVN_POOL_ROLE_SHARED ? NVN_POOL_CLASS_HOST_CACHED : NVN_POOL_CLASS_UPLOADED;
    default: return NVN_POOL_CLASS_INVALID;
    }
}

int main(void) {
    /* the flags OoT's and DKB's pools are made with (nvn.log_pools), by role */
    expect(0x22, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_MAPPED);         /* uniform blocks, vertex streams, reports */
    expect(0x24, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_HOST_CACHED);    /* object blocks: culling lists, GPU results */
    expect(0x12, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_HOST_CACHED);    /* display lists, CPU-uncached shared memory */
    expect(0xa1, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_VRAM);           /* CPU_NO_ACCESS, compressible */
    expect(0x18c, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_HOST_ONLY);     /* the render-target allocator's physical pool */
    expect(0x64, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_INVALID);        /* shader code is no heap memory */
    expect(0xa2, NVN_POOL_ROLE_DYNAMIC, NVN_POOL_CLASS_MAPPED);       /* agl's pool allocators (FontWork) */
    expect(0x22, NVN_POOL_ROLE_DYNAMIC, NVN_POOL_CLASS_MAPPED);
    expect(0x24, NVN_POOL_ROLE_GPU_INPUT, NVN_POOL_CLASS_UPLOADED);   /* in-place BFRES vertex and index data */
    expect(0x22, NVN_POOL_ROLE_GPU_INPUT, NVN_POOL_CLASS_UPLOADED);
    expect(0xa2, NVN_POOL_ROLE_GPU_INPUT, NVN_POOL_CLASS_UPLOADED);
    expect(0x64, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_HOST_CACHED);  /* NDSR's weights beside its programs */
    expect(0x21, NVN_POOL_ROLE_GPU_INPUT, NVN_POOL_CLASS_VRAM);
    expect(0x22, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_HOST_CACHED);  /* Vfx3's resource pool */
    expect(0x24, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_HOST_CACHED);
    expect(0xa4, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_HOST_CACHED);
    expect(0x0a, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_HOST_ONLY);
    expect(0x21, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_VRAM);         /* sead's shader scratch */
    expect(0x24, NVN_POOL_ROLE_IMAGES, NVN_POOL_CLASS_HOST_ONLY);    /* the texture heap */
    expect(0x21, NVN_POOL_ROLE_IMAGES, NVN_POOL_CLASS_HOST_ONLY);    /* display buffers, in-place textures */
    expect(0x18c, NVN_POOL_ROLE_IMAGES, NVN_POOL_CLASS_HOST_ONLY);
    expect(0x12, NVN_POOL_ROLE_HOST, NVN_POOL_CLASS_HOST_ONLY);      /* events, command memory */
    expect(0x62, NVN_POOL_ROLE_HOST, NVN_POOL_CLASS_HOST_ONLY);      /* shader archives */
    expect(0x22, NVN_POOL_ROLE_HOST, NVN_POOL_CLASS_HOST_ONLY);      /* descriptor pools */
    /* never classified */
    expect(0x24, NVN_POOL_ROLE_NONE, NVN_POOL_CLASS_INVALID);        /* no role: the maker needs one */
    expect(0x218, NVN_POOL_ROLE_IMAGES, NVN_POOL_CLASS_INVALID);     /* virtual: no memory */
    expect(0x18c, NVN_POOL_ROLE_SHARED, NVN_POOL_CLASS_INVALID);     /* physical outside the heap and images */
    expect(0x26, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_INVALID);        /* two CPU access flags */
    expect(0x20, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_INVALID);        /* no CPU access flag */
    expect(0x4, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_INVALID);         /* no GPU access flag */
    expect(0x424, NVN_POOL_ROLE_HEAP, NVN_POOL_CLASS_INVALID);       /* an unknown bit */
    expect(0x24, NVN_POOL_ROLES, NVN_POOL_CLASS_INVALID);            /* an unknown role */

    if (!nvn_pool_class_one_copy(NVN_POOL_CLASS_MAPPED) || !nvn_pool_class_one_copy(NVN_POOL_CLASS_HOST_CACHED) ||
        nvn_pool_class_one_copy(NVN_POOL_CLASS_UPLOADED) || nvn_pool_class_one_copy(NVN_POOL_CLASS_VRAM))
        fprintf(stderr, "FAIL: nvn_pool_class_one_copy\n"), fails++;
    /* exhaustive against the model */
    for (uint32_t f = 0; f < 0x800; f++)
        for (int role = 0; role <= NVN_POOL_ROLES; role++) expect(f, role, model(f, role));
    if (fails) return 1;
    puts("PASS: every flags x role combination: its class, or no class with a reason");
    return 0;
}
