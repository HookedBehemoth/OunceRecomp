//! libs/src/host and the threads' host code (hos_fp.c, hos_setjmp.c, hos_thread.c, nn_os_sync.c, the file system's link
//! rules), compiled from the source as it is around authored inputs.

use ounce_tests::*;
use regex::Regex;
use std::collections::{BTreeSet, HashMap};
use std::path::PathBuf;

/// writes text as name into t and compiles it: flags, the source, then tail (more sources, libraries)
fn build(t: &Tmp, compiler: &str, name: &str, text: &str, flags: &[&str], tail: &[&str]) -> PathBuf {
    let src = t.write(name, text);
    let mut args: Vec<String> = flags.iter().map(|s| s.to_string()).collect();
    args.push(src.display().to_string());
    args.extend(tail.iter().map(|s| s.to_string()));
    compile(compiler, &args, &t.join("fixture"))
}

fn libnn() -> &'static str {
    static LIB: std::sync::OnceLock<String> = std::sync::OnceLock::new();
    LIB.get_or_init(|| {
        let build = path("work/renderer");
        if build.join("build.ninja").exists() {
            run(std::process::Command::new("ninja").args(["-C", build.to_str().unwrap(), "libs/libnn.a"]));
        }
        let lib = build.join("libs/libnn.a");
        assert!(lib.exists(), "{}: build work/renderer first", lib.display());
        lib.display().to_string()
    })
}

/// os.h and os_linux.c under load: the locks exclude, the condition variable, event and semaphore lose no wake-up,
/// timeouts end, sleeps are not rounded to milliseconds; on all cores and on one (every contended wait sleeps).
#[test]
fn os() {
    let t = Tmp::new("os");
    let os_linux = path("libs/src/host/os_linux.c");
    let lib = libnn().to_string();
    let args = vec![
        "-std=c11".to_string(), "-O2".to_string(), "-Wall".to_string(), "-Wextra".to_string(), "-Werror".to_string(),
        inc("libs/include/host"), fixture_path("os_test.c").display().to_string(), os_linux.display().to_string(),
        lib, "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = args.iter().map(|s| s.as_str()).collect();
    let exe = compile(&cc(), &refs, &t.join("os_test"));
    run(&mut clean(&exe));
    if let Some(taskset) = which("taskset") {
        run(std::process::Command::new(taskset).args(["-c", "0"]).arg(&exe));
    }
}

/// os_guest_linux.c's dirty-page watch (vk_memory.cpp's WatchedVram sync) under writer threads racing a scanner: no
/// write lost once the writers stop and a filled run buffer leaves the rest for the next scan; kernel writes (pread
/// through os_file_read_at) arrive and are reported, also against a scanner re-protecting; a scan over two watched
/// ranges, an unwatched gap and an unmapped hole; 12,000 ranges at once; unwatch racing writers. userfaultfd +
/// PAGEMAP_SCAN when the kernel allows it, and the mprotect fallback (forced with os_mem_watch_test_fallback, the
/// argument `mprotect`), also with a tiny writable-page budget (faults open 64-page blocks, reports become supersets).
#[test]
fn os_mem_watch() {
    let t = Tmp::new("os-mem-watch");
    let lib = libnn().to_string();
    let args = vec![
        "-std=gnu11".to_string(), "-O2".to_string(), "-Wall".to_string(), "-Wextra".to_string(), "-Werror".to_string(),
        inc("libs/include/host"), fixture_path("os_mem_watch_test.c").display().to_string(),
        path("libs/src/host/os_guest_linux.c").display().to_string(),
        path("libs/src/host/os_linux.c").display().to_string(),
        lib, "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = args.iter().map(|s| s.as_str()).collect();
    let exe = compile(&cc(), &refs, &t.join("os_mem_watch_test"));
    run(&mut clean(&exe));
    run(clean(&exe).arg("mprotect"));
    run(clean(&exe).args(["mprotect", "8"]));
}

/// hos_thread.c syncs MXCSR to the guest FPCR before guest code runs: in thread_main, in fiber_main, and in fiber_switch
/// for the side that runs again (a new fiber inherits the FPCR).
#[test]
fn hos_fp_thread_syncs() {
    let s = read("runtime/hos_thread.c");
    let main = between(&s, "static void thread_main(void *p)", "\n}\n");
    assert!(main[..find(main, "f(c);")].contains("a64_fpcr_sync(c);"), "thread_main: MXCSR before guest code");
    let fm = between(&s, "static void fiber_main(void *p)", "\n}\n");
    assert!(find(fm, "a64_fpcr_sync(c);") < find(fm, "a64_call_received(c, f->fn);"), "fiber_main");
    let sw = between(&s, "static void fiber_switch(Ctx *from, HosFiber *to) {", "\n}\n");
    let re = Regex::new(r"(?s)os_fiber_switch\([^;]*\);\s*(/\*.*?\*/\s*)?a64_fpcr_sync\(from\);").unwrap();
    assert!(re.is_match(sw), "fiber_switch: MXCSR of `from` when it runs again");
    assert!(sw.contains("to->ctx.fpcr = from->fpcr;"));
}

/// hos_fp.c: MXCSR follows the guest FPCR (rounding, FZ as DAZ and FTZ), the MRS/MSR FPCR/FPSR helpers the lifted code
/// calls (the host's bits kept, sticky bits folded in, DE as IDC only under FZ), and MXCSR across os_linux.c's fibers
/// switched the way hos_thread.c's fiber_switch does it.
#[cfg(target_arch = "x86_64")]
#[test]
fn hos_fp() {
    let t = Tmp::new("hos-fp");
    let tail = [
        path("libs/src/host/os_linux.c").display().to_string(),
        libnn().to_string(),
        "-lstdc++".to_string(), "-lpthread".to_string(),
    ];
    let refs: Vec<&str> = tail.iter().map(|s| s.as_str()).collect();
    let exe = build(&t, &cc(), "t.c", &fixture("hos_fp_test.c"),
                    &["-O1", "-w", "-D_GNU_SOURCE", &inc("runtime"), &inc("libs/include/host")],
                    &refs);
    run(&mut clean(&exe));
}

/// hos_setjmp.c's hos_sj_call (the lifted code's call of a setjmp owner) at one optimisation level: an owner that
/// returns; one whose callee longjmps back to the owner's setjmp (hos_longjmp, the lifted longjmp's BR: the function at
/// the return address runs); nested owners where the inner one's callee longjmps to the outer owner (the inner slot dropped) or to
/// its own; many longjmps in a row without the host stack growing.
#[cfg(target_arch = "x86_64")]
fn sj_call_at(opt: &str) {
    let t = Tmp::new("sj-call");
    // (the stand-in hos.h beside hos_setjmp.c: its #include "hos.h" looks in its own folder first)
    t.write("hos.h", &fixture("hos_sj_call_hos.h"));
    t.write("hos_setjmp.c", &read("runtime/hos_setjmp.c"));
    let dir = format!("-I{}", t.path().display());
    let exe = build(&t, &cc(), "t.c", &fixture("hos_sj_call_test.c"), &[opt, "-w", &dir, &inc("libs/include/host")], &[]);
    let out = run(&mut clean(&exe));
    assert_eq!(text(&out.stdout).trim(), "ok");
}

#[cfg(target_arch = "x86_64")]
#[test]
fn hos_sj_call_o0() {
    sj_call_at("-O0");
}

#[cfg(target_arch = "x86_64")]
#[test]
fn hos_sj_call_o2() {
    sj_call_at("-O2");
}

/// The game's file system stays inside its mounts and never works through links (nn_fs.c guest_path_ok and
/// delete_tree, mods.c's RomFS walk, over os_linux.c's file functions): guest paths with ".." or "." parts are refused;
/// deleting a save folder removes a link inside it, not what it points to; the mod index leaves out links to folders
/// (two links back up made the walk endless), lists file links, and indexes nothing through a romfs folder that is a
/// link; os_path_kind marks a link as one.
#[test]
fn fs_links() {
    let fs = read("runtime/nn_fs.c");
    let mods = read("runtime/mods.c");
    let pieces = [
        block(&fs, "static int guest_path_ok(const char *rest) {"),
        block(&fs, "static void delete_tree(const char *dir) {"),
        block(&mods, "static int index_romfs(const char *host_dir, const char *rel, int depth) {"),
    ]
    .join("\n");
    let t = Tmp::new("fs-links");
    let tail = [
        path("libs/src/host/os_linux.c").display().to_string(),
        libnn().to_string(),
        "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = tail.iter().map(|s| s.as_str()).collect();
    let exe = build(&t, &cc(), "fixture.c", &fixture("fs_links_test.c").replace("@PIECES@", &pieces),
                    &["-std=gnu11", &inc("libs/include/host"), "-Wno-unused-function"],
                    &refs);
    let work = t.join("work");
    std::fs::create_dir(&work).unwrap();
    run(clean(&exe).arg(&work));
}

/// An input recording's copy of the saves (hos_main.c copy_saves): only the save folder's save/, temp/ and cache/, the
/// folders the game mounts, afresh. A window run's save folder is the data folder, which also holds the recordings: a
/// whole copy nested every recording inside itself until the paths were too long to replay.
#[test]
fn record_saves() {
    let main = read("runtime/hos_main.c");
    let pieces = [
        block(&main, "static int is_dir(const char *p) {"),
        block(&main, "static int copy_tree(const char *from, const char *to) {"),
        block(&main, "static void delete_tree(const char *p) {"),
        block(&main, "static int copy_saves(const char *from, const char *to) {"),
    ]
    .join("\n");
    assert!(main.contains("copy_saves(hos_user_dir, user)"), "hos_main.c: input.record no longer copies through copy_saves");
    let t = Tmp::new("record-saves");
    let tail = [
        path("libs/src/host/os_linux.c").display().to_string(),
        libnn().to_string(),
        "-lstdc++".to_string(), "-lpthread".to_string(), "-ldl".to_string(),
    ];
    let refs: Vec<&str> = tail.iter().map(|s| s.as_str()).collect();
    let exe = build(&t, &cc(), "fixture.c", &fixture("record_saves_test.c").replace("@PIECES@", &pieces),
                    &["-std=gnu11", &inc("libs/include/host"), "-Wno-unused-function"],
                    &refs);
    let work = t.join("work");
    std::fs::create_dir(&work).unwrap();
    run(clean(&exe).arg(&work));
}

/// The core number a guest thread is told (hos_thread.c hos_thread_core, hos_cores): a one-core mask's core; else the
/// ideal core when the mask has it (or there is no mask); else the mask's lowest core; never a core outside the mask;
/// six cores.
#[test]
fn core_number() {
    let src = read("runtime/hos_thread.c");
    let code = fixture("core_number_test.c")
        .replace("@CORES@", block(&src, "int hos_cores(void) {"))
        .replace("@CORE@", block(&src, "int hos_thread_core(HosThread *t) {"));
    let t = Tmp::new("core-number");
    let inc_libs = inc("libs/include");
    let code = format!("#include \"nn/os/os_SyncApi.h\"\n{}", code);
    let exe = build(&t, &cc(), "t.c", &code, &["-std=c11", "-Wall", "-Werror", &inc_libs], &[libnn(), "-lstdc++"]);
    run(&mut clean(&exe));
}

/// The core hos_reserved_cpus keeps (hos_thread.c pick_reserved_core): the last core of the fastest kind. On a CPU of
/// one kind the last core; on hybrid CPUs (efficiency cores of a lower class, first or last) the last performance core;
/// none with fewer than 8 logical processors, nor on a CPU of more than one kind with fewer than 4 cores of the
/// fastest kind.
#[test]
fn reserved_core() {
    let helper = block(&read("runtime/hos_thread.c"), "static uint64_t pick_reserved_core(").to_string();
    let t = Tmp::new("reserved-core");
    let exe = build(&t, &cxx(), "fixture.cpp", &fixture("reserved_core_test.cpp").replace("@HELPER@", &helper),
                    &["-std=c++20", "-Wall", "-Wextra", "-Werror"], &[]);
    run(&mut clean(&exe));
}

/// nn::os mutexes keep their lock in the guest's MutexType (libs/src/os/os_Mutex.cpp: the owner's thread id, the
/// recursion count and the futex word), through nn/os/os_SyncApi.h with a pthread harness (fixtures/mutex_word_test.c):
/// threads lock and unlock shared mutexes (recursively too) around plain counters, sleepers are marked and woken, counts
/// past the old 11-bit field hold, another thread's try fails and its unlock is ignored, release_all and relock keep
/// the count.
#[test]
fn mutex_word() {
    let t = Tmp::new("mutex-word");
    let exe = compile(
        &cc(),
        &["-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror", "-pthread", &inc("libs/include"),
          fixture_path("mutex_word_test.c").to_str().unwrap(), libnn(), "-lstdc++"],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

// ---- WaitAny's wake (nn_os_sync.c poke_multiwait_key) and the scheduling points under mw_lock, the lock its scan takes

/// comments blanked: words in them are not calls; an event wait that only tries (nn_os_event_wait(e, 0, true), event_peek's)
/// is named EVENT_TRY: any other form of the call can block
fn code_of(s: &str) -> String {
    let s = Regex::new(r"(?s)/\*.*?\*/|//[^\n]*").unwrap().replace_all(s, " ");
    Regex::new(r"\bnn_os_event_wait\s*\(([^;]*?),\s*0\s*,\s*true\s*\)").unwrap().replace_all(&s, "EVENT_TRY($1)").into_owned()
}

/// every definition of each name (one per platform behind #if included): any `name(params) {`, params with one level
/// of parentheses; keywords are not functions
fn definitions(code: &str) -> HashMap<String, Vec<String>> {
    let def = Regex::new(r"\b(\w+)\s*\(((?:[^;{}()]|\([^()]*\))*)\)\s*\{").unwrap();
    let mut defs: HashMap<String, Vec<String>> = HashMap::new();
    for m in def.captures_iter(code) {
        let name = &m[1];
        if !["if", "for", "while", "switch", "return", "sizeof"].contains(&name) {
            let at = m.get(0).unwrap();
            defs.entry(name.to_string()).or_default().push(block(&code[at.start()..], at.as_str()).to_string());
        }
    }
    defs
}

fn calls(body: &str) -> Vec<String> {
    Regex::new(r"\b(\w+)\s*\(").unwrap().captures_iter(body).map(|c| c[1].to_string()).collect()
}

/// libs' reads of an object's state that WaitAny's scan makes under mw_lock (atomic loads; multiwait_scan_libs_reads
/// checks their bodies), with the file that defines each
const LIBS_SCAN_READS: &[(&str, &str)] = &[
    ("nn_os_timer_is_ready", "libs/src/os/os_TimerEvent.cpp"),
    ("nn_os_timer_due_ns", "libs/src/os/os_TimerEvent.cpp"),
    ("nn_os_sema_is_available", "libs/src/os/os_Semaphore.cpp"),
    ("nn_os_queue_is_empty", "libs/src/os/os_MessageQueue.cpp"),
    ("nn_os_queue_is_full", "libs/src/os/os_MessageQueue.cpp"),
];

/// what wait_any's mw_lock region and everything of this file it reaches calls beyond the functions that keep the core
/// and never sleep (an allowlist: anything else, a wrapper in another file included, is reported)
fn lookup_graph_unsafe(text: &str) -> Vec<String> {
    const SAFE: &[&str] = &[
        "os_mutex_lock", "os_mutex_unlock", "os_cond_signal", "os_cond_broadcast", "os_atomic_inc", "os_atomic_dec",
        "os_atomic_add", "os_atomic_load", "os_atomic_store", "os_atomic_cas", "os_atomic_xchg", "__atomic_load_n",
        "__atomic_store_n", "malloc", "calloc", "realloc", "free", "memset", "memcpy", "memmove", "getenv", "hos_now_ns",
        "offsetof", "EVENT_TRY",
    ];
    const NOT_CALLS: &[&str] = &["if", "for", "while", "switch", "return", "sizeof", "case", "SLEEP_LETS_MW_LOCK_GO", "GP"];
    let defs = definitions(&code_of(text));
    // (wait_any's own mw_lock region: no call but its one sleep, which lets mw_lock go: the fixture checks that)
    let wa = defs.get("wait_any").map(|v| v.join("\n")).unwrap_or_default();
    let region = match (wa.find("os_mutex_lock(&mw_lock)"), wa.rfind("os_mutex_unlock(&mw_lock)")) {
        (Some(s), Some(e)) if s < e => &wa[s..e],
        _ => return vec!["wait_any (its mw_lock region was not found)".into()],
    };
    let rest = Regex::new(r"\bhos_cv_sleep\s*\(\s*&mw_cv\s*,\s*&mw_lock\s*,").unwrap().replacen(region, 1, "SLEEP_LETS_MW_LOCK_GO(");
    let indirect = Regex::new(r"\(\s*\*[^()]*\)\s*\(|(->|\.)\s*\w+\s*\(|\]\s*\(").unwrap();
    let (mut bad, mut seen) = (BTreeSet::new(), BTreeSet::new());
    let mut todo: Vec<(String, Option<String>)> =
        vec![("wait_any's mw_lock region".into(), Some(rest.into_owned())), ("holder_ready".into(), None)];
    while let Some((name, body)) = todo.pop() {
        let body = match body {
            Some(b) => b,
            None => {
                if seen.contains(&name) || !defs.contains_key(&name) {
                    continue;
                }
                seen.insert(name.clone());
                defs[&name].join("\n")
            }
        };
        // (a call through a pointer, a member or an array element: (*f)(), p->f(), s.f(), f[i]())
        if indirect.is_match(&body) {
            bad.insert(format!("{name} (an indirect call)"));
        }
        for c in calls(&body) {
            if defs.contains_key(&c) {
                todo.push((c, None));
            } else if !SAFE.contains(&c.as_str()) && !NOT_CALLS.contains(&c.as_str()) && !LIBS_SCAN_READS.iter().any(|r| r.0 == c) {
                bad.insert(format!("{name} (calls {c})"));
            }
        }
    }
    if !seen.contains("holder_ready") {
        bad.insert("holder_ready (not found)".into());
    }
    bad.into_iter().collect()
}

/// the functions of this file that, holding mw_lock, wait for a virtual core or block (a libs wait, lock or acquire)
/// themselves or through what of this file they call (hos_cv_sleep is fine: it lets the lock go before taking a core
/// back)
fn locked_regions_unsafe(text: &str) -> Vec<String> {
    let core_wait = Regex::new(
        r"\b(hos_vcore_\w+|vc_\w+|a64_poll\w*|hos_yield\w*|hos_thread_wait|hos_sleep\w*|os_sleep\w*|os_yield|nn_os_\w+_(?:lock|wait|acquire|relock|get|put))\s*\(",
    )
    .unwrap();
    let scan_lock = Regex::new(r"os_(?:mutex|rwlock)_lock(?:_shared)?\(\s*&\s*(mw_lock)\s*\)").unwrap();
    let defs = definitions(&code_of(text));
    fn waits_for_core(name: &str, stack: &mut Vec<String>, defs: &HashMap<String, Vec<String>>, core_wait: &Regex,
                      memo: &mut HashMap<String, bool>) -> bool {
        if !memo.contains_key(name) {
            let v = if stack.iter().any(|s| s == name) {
                false
            } else {
                stack.push(name.to_string());
                let mut any = false;
                for b in &defs[name] {
                    if core_wait.is_match(b)
                        || calls(b).iter().any(|c| defs.contains_key(c) && waits_for_core(c, stack, defs, core_wait, memo))
                    {
                        any = true;
                        break;
                    }
                }
                stack.pop();
                any
            };
            memo.insert(name.to_string(), v);
        }
        memo[name]
    }
    let mut memo = HashMap::new();
    let mut bad = BTreeSet::new();
    for (name, bodies) in &defs {
        for b in bodies {
            for m in scan_lock.captures_iter(b) {
                let rel = Regex::new(&format!(r"os_(?:mutex|rwlock)_unlock(?:_shared)?\(\s*&\s*{}\s*\)", regex::escape(&m[1]))).unwrap();
                let after = &b[m.get(0).unwrap().end()..];
                let region = rel.find(after).map(|r| &after[..r.start()]).unwrap_or(after);
                if core_wait.is_match(region)
                    || calls(region).iter().any(|c| defs.contains_key(c) && waits_for_core(c, &mut Vec::new(), &defs, &core_wait, &mut memo))
                {
                    bad.insert(format!("{name} (holding {})", &m[1]));
                }
            }
        }
    }
    bad.into_iter().collect()
}

/// the fixture: the watched-address table and poke_multiwait_key, event_peek, and the multi-wait section (the holders,
/// Link/Unlink/UnlinkAll/MoveAll, holder_ready and wait_any), its HLEs named for the harness
fn multiwait_fixture(source: &str) -> String {
    let parts = [
        between(source, "typedef struct { uint64_t key; int n; } MwWatched;", "/* how long a wait spins").to_string(),
        block(source, "static int event_peek(uint64_t key) {").to_string(),
        between(source, "/* ---- multi-wait: holders over", "/* ---- system events made by the SDK itself").to_string(),
    ];
    let mut defines = Vec::new();
    for (alias, name) in [("LINK", r"\d+LinkMultiWaitHolderE\w*"), ("UNLINK", r"\d+UnlinkMultiWaitHolderE\w*"),
                          ("UNLINKALL", r"\d+UnlinkAllMultiWaitHolderE\w*"), ("MOVEALL", r"\d+MoveAllMultiWaitHolderE\w*"),
                          ("INIT_MW", r"\d+InitializeMultiWaitE\w*"),
                          ("HOLDER_EVENT", r"\d+InitializeMultiWaitHolderE\w*?_9EventTypeE"),
                          ("HOLDER_THREAD", r"\d+InitializeMultiWaitHolderE\w*?_10ThreadTypeE"),
                          ("HOLDER_TIMER", r"\d+InitializeMultiWaitHolderE\w*?_14TimerEventTypeE"),
                          ("HOLDER_SEMA", r"\d+InitializeMultiWaitHolderE\w*?_13SemaphoreTypeE"),
                          ("HOLDER_QUEUE", r"\d+InitializeMultiWaitHolderE\w*?_16MessageQueueTypeE\w*")] {
        let m = Regex::new(&format!(r"HLE\((_ZN2nn2os{name})\)")).unwrap().captures(&parts[2]).unwrap_or_else(|| panic!("no HLE for {alias}"));
        defines.push(format!("#define {alias} {}", &m[1]));
    }
    fixture("multiwait_wake_test.cpp").replace("@FUNCTIONS@", &format!("{}\n{}", parts.join("\n"), defines.join("\n")))
}

/// No scheduling point (a call that can give the virtual core up or wait for one, or sleep, or block in libs: what
/// turns mw_lock into a stall of every signaller) while holding mw_lock, nor in anything WaitAny's scan reaches under
/// mw_lock (an allowlist of the calls there: in libs only the reads of LIBS_SCAN_READS and an event wait that only
/// tries). Each check is shown to catch its controls; a control whose anchor is gone fails, so a reshaped function
/// updates the check. Every poke_multiwait_key call passes the object that changed.
#[test]
fn multiwait_scan_has_no_scheduling_point() {
    let source = read("runtime/nn_os_sync.c");
    let unsafe_ = locked_regions_unsafe(&source);
    assert!(unsafe_.is_empty(), "sleeps, yields or blocks while holding mw_lock: {}", unsafe_.join(", "));
    for (what, old, new) in [
        ("a checkpoint in Link holding mw_lock", "    h->mw = mw;\n", "    h->mw = mw;\n    hos_vcore_checkpoint();\n"),
        ("a sleep in poke_multiwait_key holding mw_lock", "    const int wake = mw_watch_incomplete",
         "    os_sleep_ns(1000000);\n    const int wake = mw_watch_incomplete"),
        ("a blocking event wait in UnlinkAll holding mw_lock", "        mw->links[i]->mw = NULL;\n",
         "        mw->links[i]->mw = NULL;\n        nn_os_event_wait(GP(mw->links[i]->event), 1000, false);\n"),
    ] {
        assert!(source.contains(old), "the locked-region check's control '{what}' lost its anchor: update the test");
        assert!(!locked_regions_unsafe(&source.replacen(old, new, 1)).is_empty(), "the locked-region check missed {what}");
    }

    let unsafe_ = lookup_graph_unsafe(&source);
    assert!(unsafe_.is_empty(), "reached from WaitAny's scan under mw_lock, a scheduling point in {}", unsafe_.join(", "));
    let ready = "static int holder_ready(GuestMultiWaitHolder *h) {";
    let peek = "static int event_peek(uint64_t key) {";
    let controls: Vec<(&str, String, String)> = vec![
        ("a checkpoint in holder_ready", ready.into(), format!("{ready} hos_vcore_checkpoint();")),
        ("a vcore yield in event_peek", peek.into(), format!("{peek} hos_vcore_yield();")),
        ("a sleep in event_peek", peek.into(), format!("{peek} os_sleep_ns(1000000);")),
        ("a call through a pointer in holder_ready", ready.into(), format!("{ready} (*ready_hook)();")),
        ("a call through an array element in holder_ready", ready.into(), format!("{ready} ready_observers[0]();")),
        ("event_wait back in the scan", "case H_EVENT: return event_peek(h->event);".into(),
         "case H_EVENT: return event_wait(h->event, 0, 1);".into()),
        ("an event wait that is not a try in event_peek", "nn_os_event_wait(GP(key), 0, true)".into(),
         "nn_os_event_wait(GP(key), 1000000, false)".into()),
        ("a blocking libs call in holder_ready", "case H_SEMA: return nn_os_sema_is_available(GP(h->event)) ? 1 : 0;".into(),
         "case H_SEMA: nn_os_sema_acquire(GP(h->event)); return 1;".into()),
        ("a periodic checkpoint in WaitAny's holder loop", "for (int i = 0; i < mw->nlinks && !found; i++) {".into(),
         "for (int i = 0; i < mw->nlinks && !found; i++) { if (i && (i & 63) == 0) hos_vcore_checkpoint();".into()),
        ("a second sleep in WaitAny's mw_lock region", "        if (found) break;".into(),
         "        if (found) break;\n        hos_cv_sleep(&mw_cv, &mw_lock, 0);".into()),
    ];
    for (what, old, new) in &controls {
        assert!(source.contains(old.as_str()), "the check's control '{what}' lost its anchor {:?}: update the test", &old[..old.len().min(60)]);
        assert!(!lookup_graph_unsafe(&source.replacen(old.as_str(), new, 1)).is_empty(), "the check missed {what}");
    }

    let pokes: Vec<String> =
        Regex::new(r"poke_multiwait_key\((.*?)\);").unwrap().captures_iter(&source).map(|c| c[1].to_string()).collect();
    let object = Regex::new(r"^(\w+|ARG\(\d\))$").unwrap();
    assert!(!pokes.is_empty() && pokes.iter().all(|c| object.is_match(c) && c != "0"), "a poke_multiwait_key call without the object: {pokes:?}");
}

/// What WaitAny's scan calls in libs under mw_lock never blocks: the reads of LIBS_SCAN_READS reach no futex wait,
/// sleep, yield or lock, nor does an event wait that only tries (TryWaitImpl, which WaitImpl returns before anything
/// else when asked to try). Shown to catch a wait put into each.
#[test]
fn multiwait_scan_libs_reads() {
    let blocking = Regex::new(r"\b(Futex\w*|SleepNs|LockWord\w*|LockMutex|Wait\w*Impl|nanosleep|clock_nanosleep|sched_yield|os_yield|syscall)\s*\(").unwrap();
    for (f, file) in LIBS_SCAN_READS {
        let src = read(file);
        let body = block(&src, &format!("{f}(const "));
        assert!(!blocking.is_match(body), "{f} ({file}) can block: {body}");
        assert!(blocking.is_match(&body.replacen('{', "{ detail::FutexWait(nullptr, 0);", 1)), "the check missed a futex wait in {f}");
    }
    let ev = read("libs/src/os/os_Event.cpp");
    let wait = block(&ev, "bool nn_os_event_wait(");
    assert!(wait.contains("WaitImpl(") && wait.contains("try_only)"), "nn_os_event_wait does not pass try_only to WaitImpl: {wait}");
    let imp = block(&ev, "bool WaitImpl(");
    let first = imp[imp.find('{').unwrap() + 1..].trim_start();
    assert!(first.starts_with("if (tryOnly) return TryWaitImpl(e);"), "WaitImpl does something before a try returns: {imp}");
    let try_ = block(&ev, "bool TryWaitImpl(");
    assert!(!blocking.is_match(try_), "TryWaitImpl can block: {try_}");
    assert!(blocking.is_match(&try_.replacen('{', "{ detail::SleepNs(1);", 1)), "the check missed a sleep in TryWaitImpl");
}

/// A WaitAny is woken only by an object some holder links into a multi-wait (nn_os_sync.c poke_multiwait_key), compiled
/// with a harness that counts the wakes and every read of an object's state (libs' objects faked by address): an
/// unwatched change wakes no WaitAny; link, unlink, unlink all and move all keep the counts by address and read no
/// object; a re-initialized watched event still wakes; WaitAny's scan (try, timed, untimed; manual and auto-clear
/// events, every holder kind) only tries event waits and sleeps only letting mw_lock go; an allocation failure keeps wakes.
#[test]
fn multiwait_wake() {
    let source = read("runtime/nn_os_sync.c");
    let t = Tmp::new("multiwait-wake");
    let exe = build(&t, &cxx(), "fixture.cpp", &multiwait_fixture(&source), &["-std=c++17", "-O1", "-w"], &[]);
    run(&mut clean(&exe));
}
