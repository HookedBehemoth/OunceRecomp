//! The host's memory in the folders of libs that hold the game's objects. A block of the game's heaps given to the
//! host's delete ends the program ("free(): invalid pointer"), and the game cannot give back one of the host's; both
//! compile. So there a plain new, a plain delete and the C library's malloc and free are errors, but in the functions of
//! tools/lint/host-memory.tsv, whose memory is libs' own from its making to its end. The game's: `new (pHeap, alignment)`,
//! engine::heap_delete, sead::DeleteArray, sead::FreeOnHeap, and SEAD_HEAP_OBJECT() in a class (sead_Heap.h).
//!
//! The rows are the scan's of the virtual calls' check (virtuals.rs, src/boundary_shim.cpp).

use std::path::Path;

const EXCEPTIONS: &str = "tools/lint/host-memory.tsv";
/// The folders of libs/src and libs/include (the game's patches too)
const GAME_FACING: [&str; 10] = ["agl", "engine", "g3d", "game", "gsys", "mem", "sead", "tera", "ui2d", "vfx"];

fn is_game_facing(file: &str) -> bool {
    let rest = file.strip_prefix("libs/src/").or_else(|| file.strip_prefix("libs/include/"));
    file.starts_with("games/") || rest.is_some_and(|r| GAME_FACING.iter().any(|f| r.trim_start_matches("nn/").starts_with(&format!("{f}/"))))
}

pub(crate) fn check_rows(rows: &[String], exceptions: &[String]) -> Vec<String> {
    let mut used = vec![false; exceptions.len()];
    let mut errors = Vec::new();
    for r in rows {
        let f: Vec<&str> = r.split('\t').collect();
        let ["hostmem", file, line, what, caller] = f[..] else { continue };
        // (a header by the way the source names it: work/renderer/../../libs/include/...)
        let file = file.rfind("/../").map_or(file, |i| &file[i + 4..]);
        if !is_game_facing(file) {
            continue;
        }
        // (the function's name, or that of the one a lambda is in)
        let known = exceptions.iter().position(|e| caller.strip_prefix(e.as_str()).is_some_and(|rest| rest.starts_with([' ', '(', '<'])));
        match known {
            Some(i) => used[i] = true,
            None => errors.push(format!(
                "{file}:{line}: [host-memory] {what}: the host's memory, in a folder of the game's objects: use the game's heap (sead/sead_Heap.h), or list the function in {EXCEPTIONS} when the memory is libs' own from its making to its end"
            )),
        }
    }
    let unused = exceptions.iter().zip(used).filter(|(_, u)| !u);
    errors.extend(unused.map(|(e, _)| format!("{EXCEPTIONS}: [host-memory] {e}: it takes none of the host's memory: remove its row")));
    errors
}

pub(crate) fn check(repo: &Path, rows: &[String]) -> Vec<String> {
    let exceptions: Vec<String> = super::virtuals::rows_of(repo, EXCEPTIONS).into_iter().map(|r| r[0].clone()).collect();
    check_rows(rows, &exceptions)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_hosts_memory_is_an_error_among_the_games_objects() {
        let rows: Vec<String> = [
            "hostmem\tlibs/src/tera/a.cpp\t7\tdelete\ttera::Drop void (void)",
            "hostmem\twork/renderer/../../libs/include/nn/vfx/a.h\t3\tdelete\tnn::vfx::Slot<int>::~Slot void (void)",
            "hostmem\tlibs/src/ui2d/b.cpp\t9\tnew Texels\tui2d::Glyph::Begin void (void)",
            "hostmem\tlibs/src/vk/c.cpp\t2\tdelete\tvk::End void (void)",
        ]
        .map(String::from)
        .to_vec();
        let errors = check_rows(&rows, &["nn::vfx::Slot".into(), "ui2d::Glyph::Begin".into(), "ui2d::Glyph::End".into()]);
        assert_eq!(errors.len(), 2, "{errors:?}");
        assert!(errors[0].starts_with("libs/src/tera/a.cpp:7: [host-memory] delete"));
        assert!(errors[1].contains("ui2d::Glyph::End: it takes none"));
    }
}
