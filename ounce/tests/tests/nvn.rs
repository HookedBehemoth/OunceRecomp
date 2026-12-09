//! The native NVN layer (runtime/nvn_native.c, libs' ounce_NvnLayout.cpp and ounce_NvnHandles.cpp), the render-target pool (nn_applet.c) and the host copies the game asks for (nn_libc.c, nn_fs.c, nn_video.c), compiled from
//! the source as it is around authored memory. No game or GPU.

use ounce_tests::*;
use std::path::PathBuf;

/// The direct typed Vulkan command ABI (renderer/api/gpu_cmd_api.h + renderer/vk_cmd_api.cpp): every slot is covered
/// and non-null, per-frame lists execute directly without packet buffering, and load-time packets replay faithfully.
#[test]
fn gpu_cmd_api() {
    let t = Tmp::new("gpu-cmd-api");
    let cxx = cc().replace("clang", "clang++").replace("gcc", "g++");
    let exe = compile(
        &cxx,
        &["-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
          &inc("renderer"), &inc("renderer/api"), &inc("runtime/os"), &inc("third_party/headers"),
          fixture_path("gpu_cmd_api_test.cpp").to_str().unwrap(),
          path("renderer/vk_cmd_api.cpp").to_str().unwrap()],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

/// a source of libs' ounce library (libs/src/ounce, C++ behind a C header) compiled into t as an object, with
/// libs/meson.build's flags and include folders for it
fn ounce_object(t: &Tmp, rel: &str) -> String {
    let src = path(rel);
    let obj = t.join(&format!("{}.o", src.file_stem().unwrap().to_string_lossy()));
    compile(
        &cxx(),
        &["-c", "-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
          &inc("libs/include"), &inc("renderer/api"), &inc("runtime"), &inc("runtime/os"), src.to_str().unwrap()],
        &obj,
    );
    obj.display().to_string()
}

/// Direct host command-handle table (runtime/nvn_handles.h, libs/src/ounce/ounce_NvnHandles.cpp): publish, lock-free
/// lookup, control-memory range retirement, ABA-safe generation bumps, and explicit handle finalization.
#[test]
fn command_handles() {
    let t = Tmp::new("nvn-handles");
    let handles = ounce_object(&t, "libs/src/ounce/ounce_NvnHandles.cpp");
    let exe = compile(
        &cc(),
        &["-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
          &inc("runtime"), &inc("runtime/os"),
          fixture_path("nvn_handles_test.c").to_str().unwrap(), &handles],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

/// writes text as name into t and compiles it: flags, the source, then tail (more sources, libraries)
fn build(t: &Tmp, compiler: &str, name: &str, text: &str, flags: &[&str], tail: &[&str]) -> PathBuf {
    let src = t.write(name, text);
    let mut args: Vec<String> = flags.iter().map(|s| s.to_string()).collect();
    args.push(src.display().to_string());
    args.extend(tail.iter().map(|s| s.to_string()));
    compile(compiler, &args, &t.join("fixture"))
}

/// The block-linear to linear copy (renderer/api/rx_nvn.h, libs/src/ounce/ounce_NvnLayout.cpp; fixtures/nvn_deswizzle_test.c).
#[test]
fn deswizzle() {
    let t = Tmp::new("deswizzle");
    let layout = ounce_object(&t, "libs/src/ounce/ounce_NvnLayout.cpp");
    let exe = compile(
        &cc(),
        &["-std=c11", "-Wall", "-Wextra", "-Werror", &inc("runtime"), &inc("renderer/api"), "-Wno-unused-parameter",
          "-Wno-sign-compare", fixture_path("nvn_deswizzle_test.c").to_str().unwrap(), &layout],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

/// Every guarded memory-pool accessor (flags, size, map, buffer address, invalidate mapped range) called with no pool
/// answers 0 or returns without touching anything, built at -O2 where a check after the dereference is folded away
/// (nvnMemoryPoolGetFlags(NULL) from the day-to-night change read guest 0x4); a real pool still answers, its map with the
/// pointer its class gave it (not its storage), and its invalidate reaches the renderer.
#[test]
fn null_pool() {
    let s = read("runtime/nvn_native.c");
    let fx = fixture("nvn_null_pool_test.c")
        .replace("@GUARD@", block(&s, "static int no_pool(Ctx *c, const char *what)"))
        .replace("@FLAGS@", block(&s, "NV(nvnMemoryPoolGetFlags)"))
        .replace("@SIZE@", block(&s, "NV(nvnMemoryPoolGetSize)"))
        .replace("@MAP@", block(&s, "NV(nvnMemoryPoolMap)"))
        .replace("@ADDRESS@", block(&s, "NV(nvnMemoryPoolGetBufferAddress)"))
        .replace("@INVALIDATE@", block(&s, "NV(nvnMemoryPoolInvalidateMappedRange)"));
    let t = Tmp::new("nvn-null-pool");
    let exe = build(&t, &cc(), "fixture.c", &fx, &["-std=c11", "-O2", "-fno-strict-aliasing"], &[]);
    run(&mut clean(&exe));
}

/// The memory pools' class decision table (renderer/api/nvn_pool_role.h nvn_pool_classify): the flags x role combinations
/// OoT and DKB make, each to its class, the ones no rule covers to none (fatal), and every one of the 2048 flags words
/// under every role against the rules written out apart (fixtures/nvn_pool_class_test.c).
#[test]
fn pool_classes() {
    let t = Tmp::new("nvn-pool-class");
    let exe = build(&t, &cc(), "fixture.c", &fixture("nvn_pool_class_test.c"),
                    &["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-const-variable", &inc("renderer/api")], &[]);
    run(&mut clean(&exe));
}

/// The pools' runtime side (runtime/nvn_native.c), read from the source: nvnMemoryPoolMap and nvnBufferMap return the
/// pointer the class gave the pool at its creation; a host-cached pool's NVN address is retargeted to its mapping and its
/// storage sealed until its finalize, unsealed there before the back end copies the pool's bytes back;
/// an uploaded pool's storage is read-only while it lives (a CPU write is fatal, a file read into it and the game's
/// flushes upload the range); a heap scope holds over the scopes around it, else the outermost.
#[test]
fn pool_runtime() {
    let s = read("runtime/nvn_native.c");
    assert!(block(&s, "NV(nvnMemoryPoolMap)").contains("RET(o->cpu)"));
    assert!(block(&s, "NV(nvnBufferMap)").contains("pool->cpu + (uint64_t)o->off"));
    let init = block(&s, "NV(nvnMemoryPoolInitialize,");
    assert!(find(init, "rx_nvn_pool_create(") < find(init, "gpu_address_retarget(o->gpu, o->cpu)"));
    assert!(find(init, "gpu_address_retarget(o->gpu, o->cpu)") < find(init, "os_cpu_mapping_protect((void *)(uintptr_t)o->mem, (size_t)o->size, OS_CPU_NO_ACCESS) != OS_OK"));
    assert!(init.contains("NVN_POOL_ROLE_NONE") && init.contains("die("), "a pool no role covers stops the game");
    let fin = block(&s, "NV(nvnMemoryPoolFinalize)");
    assert!(find(fin, "os_cpu_mapping_protect((void *)(uintptr_t)o->mem, (size_t)o->size, OS_CPU_READ_WRITE) != OS_OK") < find(fin, "rx_nvn_pool_destroy("));
    assert!(init.contains("upool_add(o, by)"), "an uploaded pool's storage is read-only from its creation");
    assert!(find(fin, "upool_remove(o)") < find(fin, "rx_nvn_pool_destroy("));
    assert!(block(&s, "static int upool_fault(").contains("die("), "a CPU write into an uploaded pool stops the game");
    let fr = block(&s, "void nvn_pool_file_read(");
    assert!(fr.contains("rx_nvn_pool_upload(") && fr.contains("OS_CPU_READ_WRITE") && fr.contains("OS_CPU_READ)"));
    assert!(read("runtime/nn_fs.c").contains("nvn_pool_file_read(buf, size, 1)"), "a file read into an uploaded pool is uploaded");
    for f in ["NV(nvnMemoryPoolFlushMappedRange)", "NV(nvnBufferFlushMappedRange)"] {
        let b = block(&s, f);
        assert!(b.contains("NVN_POOL_CLASS_UPLOADED") && b.contains("rx_nvn_pool_upload("), "{f}: an uploaded pool's range uploaded");
    }
    let role = block(&s, "static int role_now(const char **by)");
    assert!(role.contains("NVN_POOL_ROLE_HEAP ? top : 0"));
    for gone in ["nvn_claim", "claim_now", "poolcensus"] {
        assert!(!s.contains(gone), "nvn_native.c still has {gone}");
    }
}

/// nvnBufferMap: a pool-less buffer gets zeroed writable scratch large enough for it (a zero-size one too, in a fresh
/// process), a repeated map keeps its pointer and contents, growing keeps the earlier map; pooled maps go through the
/// pool's class pointer (a host-cached pool's mapping, not its storage) at their offset, a pool without CPU memory and a
/// null buffer stay unmapped and allocate nothing.
#[test]
fn buffer_map() {
    let s = read("runtime/nvn_native.c");
    let fx = fixture("nvn_buffer_map_test.c")
        .replace("@SCRATCH@", block(&s, "static uint64_t scratch_map("))
        .replace("@MAPPING@", block(&s, "NV(nvnBufferMap)"));
    let t = Tmp::new("nvn-buffer-map");
    let exe = build(&t, &cc(), "fixture.c", &fx, &["-std=c11", "-O2", "-fno-strict-aliasing"], &[]);
    run(&mut clean(&exe));
    run(clean(&exe).arg("zero-size"));
}

/// The native NVN layer keeps its host pointers in host tables and checks guest ranges against the guest window
/// (nvn_native.c and hos.h's real functions, rx_nvn.h's layouts, a small window of test memory): a guest range is
/// accepted only inside the window, wrapping ranges too; a command buffer's recording buffer is found through its own
/// slot only (another object's slot number gets a new slot), through each thread's free slots, and Finalize gives the
/// slot back; ReadTexels / WriteTexels' extent covers every row and image, and strides that wrap give 0.
#[test]
fn host_tables() {
    let nvn = read("runtime/nvn_native.c");
    let hos = read("runtime/hos.h");
    let start = nvn[..find(&nvn, "} cmd_rec;")].rfind("typedef struct {").expect("cmd_rec's typedef");
    let table_decls = &nvn[start..start + find(&nvn[start..], "static cmd_rec *cmd_slot(")];
    let pieces = [
        block(&hos, "static inline void *hos_guest_range("),
        block(&nvn, "static void *gw("),
        block(&nvn, "static const void *in_window("),
        table_decls,
        block(&nvn, "static cmd_rec *cmd_slot("),
        block(&nvn, "static uint32_t cmd_slot_new_locked("),
        "static _Thread_local uint32_t cmd_tl_free[64];\nstatic _Thread_local uint32_t cmd_tl_n;",
        block(&nvn, "static uint32_t cmd_slot_take("),
        block(&nvn, "static void cmd_slot_give("),
        block(&nvn, "static cmd_rec *cmd_adopt("),
        block(&nvn, "static cmd_rec *cmd_host("),
        block(&nvn, "static void cmd_release("),
        block(&nvn, "static uint64_t texels_extent("),
    ]
    .join("\n");
    let t = Tmp::new("nvn-host-tables");
    let exe = build(&t, &cc(), "fixture.c", &fixture("nvn_host_tables_test.c").replace("@PIECES@", &pieces),
                    &["-std=gnu11", "-O1", "-fno-strict-aliasing", &inc("renderer/api"), &inc("runtime")], &[]);
    run(&mut clean(&exe));
}

/// nvnTextureBuilderSetSwizzle with no builder (the ocarina note sheet's first build passed 0, and the setter wrote
/// guest 0x5c) uses a zeroed scratch builder and logs once; a real builder keeps its swizzle and logs nothing.
#[test]
fn tex_builder_guard() {
    let s = read("runtime/nvn_native.c");
    let fx = fixture("nvn_tex_builder_guard_test.c")
        .replace("@GUARD@", block(&s, "static nvn_tex_builder *tb_or_scratch(void *p, uint64_t lr)"))
        .replace("@TB@", "#define TB(p) tb_or_scratch((p), c->x[30])")
        .replace("@SWIZZLE@", block(&s, "NV(nvnTextureBuilderSetSwizzle)"));
    let t = Tmp::new("nvn-tex-builder");
    let exe = build(&t, &cc(), "fixture.c", &fx, &["-std=c11", "-O2", "-fno-strict-aliasing"], &[]);
    run(&mut clean(&exe));
}

/// nvnDeviceGetTextureHandle with SDK-observed boundary values: Castle Town's guard house passes texture -1 and sampler
/// 264, which the SDK answers with UINT64_MAX; texture 0 gives 0 whatever the sampler; signed ids and 32-bit
/// arguments; no other register changes. 13 cases, one process each.
#[test]
fn texture_handle() {
    let body = block(&read("runtime/nvn_native.c"), "NV(nvnDeviceGetTextureHandle)").to_string();
    let t = Tmp::new("nvn-texture-handle");
    let exe = build(&t, &cc(), "fixture.c", &fixture("nvn_texture_handle_test.c").replace("@BODY@", &body), &["-std=c11", "-O2"], &[]);
    let failed: Vec<String> = (0..13)
        .filter_map(|case| {
            let out = output(clean(&exe).arg(case.to_string()));
            (!out.status.success()).then(|| format!("case {case}: {} {}", out.status, text(&out.stderr).trim()))
        })
        .collect();
    assert!(failed.is_empty(), "{failed:?}");
}

/// The render-target pool's size (nn_applet.c hos_rt_pool_size): a 512 MiB floor (the 305 MiB default crashed in
/// Castle Town's guard house), growth for 4K and ultrawide pictures up to 3840 x 2160 of room, the game's own larger
/// size, and rt_pool_mb overrides, below the floor too. 12 cases.
#[test]
fn rt_pool_minimum() {
    let body = block(&read("runtime/nn_applet.c"), "uint64_t hos_rt_pool_size(uint64_t game)").to_string();
    let t = Tmp::new("rt-pool-minimum");
    let exe = build(&t, &cc(), "fixture.c", &fixture("rt_pool_minimum_test.c").replace("@BODY@", &body), &["-std=c11", "-O2"], &[]);
    run(&mut clean(&exe));
}

/// nn::fs reads and writes take guest buffers only, GetFileSize answers 0 for a handle with no size, and
/// ReadDecoderOutputImageNv12 reads nothing when the pool's NV12 allocation failed (its NULL plus an offset was any
/// host address).
#[test]
fn guest_buffers_checked() {
    let fs = read("runtime/nn_fs.c");
    assert!(block(&fs, "static uint64_t read_at(").contains("if (!hos_guest_range(buf, size)) return 0;"),
            "read_at writes into a buffer it did not check");
    assert!(block(&fs, "HLE(_ZN2nn2fs9WriteFileENS0_10FileHandleElPKvmRKNS0_11WriteOptionE)").contains("hos_guest_range(ARG(2), ARG(3))"),
            "WriteFile reads a buffer it did not check");
    assert!(block(&fs, "HLE(_ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE)").contains("sz > 0 ? (uint64_t)sz : 0"),
            "GetFileSize can answer with the host stack's bytes");
    let video = read("runtime/nn_video.c");
    assert!(block(&video, "HLE(_ZN2nn5codec26ReadDecoderOutputImageNv12E").contains("!o->nv12"),
            "ReadDecoderOutputImageNv12 reads a pool whose NV12 was not allocated");
}

/// The memcpy, memmove and memset replacements (nn_libc.c's PATCH_FUNC_SYM, with patch.h as it is) copy/move/set
/// native host pointers directly with zero range validation.
#[test]
fn guest_copies() {
    let t = Tmp::new("guest-copies");
    t.write("hos.h", &fixture("guest_copies_hos.h"));
    // (beside the stand-in hos.h: an include in quotes looks in the including file's folder first)
    t.write("nn_libc.c", &read("runtime/nn_libc.c"));
    let dir = format!("-I{}", t.path().display());
    let exe = build(&t, &cc(), "fixture.c", &fixture("guest_copies_test.c"), &["-std=gnu11", "-Wall", "-Wextra", &dir, &inc("runtime")], &[]);
    run(&mut clean(&exe));
}
