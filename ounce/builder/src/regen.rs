//! The generated files a checkout commits (each says "written by ... do not edit") without merging them by hand, and
//! the tables it does not commit.
//!
//! - `ounce regen <game>`: brings the tables made from libs' declarations up to date in work/<game>/ (boundary.tsv, the
//!   boundary's inventory, and ports.tsv, the ports map: tables.rs; never committed, the build makes them too), then
//!   rewrites tools/boundary/counts.tsv (`ounce lint --write-counts`) if the tree gives other counts, and says so. The
//!   counts merge as counts (below), so in the normal case it rewrites nothing; after a conflict taken by hand it does.
//!   docs/graphics/seam/nvn-ownership.tsv is not among them: `ounce nvn --write` needs the coverage runs.
//! - `ounce tool merge-table <base> <ours> <theirs> <path>`: git's merge driver for them (.gitattributes
//!   `merge=ounce-table`, set up once by `git config merge.ounce-table.driver ...`, docs/agents.md). Their rows do not
//!   depend on each other, so two branches that each add, change or remove rows merge as rows, not as lines of text; the
//!   file's `ounce-table` attribute says how: `rows` (a row as often as the side that changed its count has it, both
//!   alike once), `counts` (the last column a count, the others its key: the base's and both sides' changes, a row of 0 left
//!   out), `cells` (the first column a key; a column changed on one side takes that side's, on both theirs', which is
//!   the commit a rebase replays). The header (the comment lines and the columns' line) is the side's that changed it.
//!   New rows go after the row before them on their side. `ounce regen` afterwards checks the tree gives the same.

use crate::fail;
use std::collections::{BTreeMap, HashMap};
use std::process::Command;

/// the committed file `ounce regen` rewrites, relative to the checkout
const COUNTS: &str = "tools/boundary/counts.tsv";

/// `ounce regen <game>`
pub fn command(args: &[String]) {
    let (layout, game, rest) = crate::commands::game_args("regen", args);
    if let Some(a) = rest.first() {
        fail(format!("regen: what is {a}? (ounce help)"));
    }
    if !game.spine {
        fail(format!("regen: {} declares no boundary (no spine in its game.toml)", game.name));
    }
    let root = &layout.root;
    let inventory = crate::tables::boundary(&layout);
    let ports = crate::tables::write_ports(&layout, &inventory);
    println!("regen: current: {}, {}", inventory.display(), ports.display());
    let before = std::fs::read(root.join(COUNTS)).ok();
    let text = std::fs::read_to_string(&inventory).unwrap_or_else(|e| fail(format!("{}: {e}", inventory.display())));
    crate::lint::census::write(root, &text);
    if std::fs::read(root.join(COUNTS)).ok() == before {
        println!("regen: {COUNTS} is what the tree gives: nothing to commit");
    } else {
        println!("regen: rewritten: {COUNTS} (commit it)");
    }
}

/// The header (the comment lines, then the columns' line) and the rows of a table's text
fn split(text: &str) -> (Vec<&str>, Vec<&str>) {
    let lines: Vec<&str> = text.lines().collect();
    let k = lines.iter().position(|l| !l.starts_with('#')).map_or(lines.len(), |k| k + 1);
    (lines[..k].to_vec(), lines[k..].iter().copied().filter(|l| !l.is_empty()).collect())
}

/// Ours' rows that `kept` keeps, in its order, and theirs' rows that `new` adds (rows the same when `id` is): each
/// between the rows before and after it on their side, among ours' rows there before the first that sorts after it
fn order<'a>(ours: &[&'a str], theirs: &[&'a str], id: &dyn Fn(&str) -> String, kept: &dyn Fn(&str) -> bool, new: &mut dyn FnMut(&str) -> bool) -> Vec<&'a str> {
    let mut out: Vec<&str> = ours.iter().copied().filter(|r| kept(r)).collect();
    let at = |out: &[&str], r: &str| out.iter().rposition(|x| id(x) == id(r));
    let mut after: Option<&str> = None;
    for (j, &r) in theirs.iter().enumerate() {
        if new(r) {
            let lo = after.and_then(|a| at(&out, a)).map_or(0, |k| k + 1);
            let hi = theirs[j + 1..].iter().find_map(|n| at(&out, n).filter(|&k| k >= lo)).unwrap_or(out.len());
            let pos = (lo..hi).find(|&k| out[k] > r).unwrap_or(hi);
            out.insert(pos, r);
        }
        if at(&out, r).is_some() {
            after = Some(r);
        }
    }
    out
}

/// The merged table, or why it cannot be merged
pub fn merge(mode: &str, base: &str, ours: &str, theirs: &str) -> Result<String, String> {
    let ((hb, rb), (ho, ro), (ht, rt)) = (split(base), split(ours), split(theirs));
    let header = if ho == hb { &ht } else { &ho };
    let rows: Vec<String> = match mode {
        "rows" => {
            let count = |rs: &[&str]| {
                let mut m = HashMap::<String, i64>::new();
                for r in rs {
                    *m.entry(r.to_string()).or_default() += 1;
                }
                m
            };
            let (cb, co, ct) = (count(&rb), count(&ro), count(&rt));
            let n = |m: &HashMap<String, i64>, r: &str| m.get(r).copied().unwrap_or(0);
            // (a row's count: the side's that changed it; both alike, once; both otherwise, both changes)
            let want = |r: &str| match (n(&cb, r), n(&co, r), n(&ct, r)) {
                (_, o, t) if o == t => o,
                (b, o, t) if o == b => t,
                (b, o, t) if t == b => o,
                (b, o, t) => (o + t - b).max(0),
            };
            // (ours' rows as many times as the merge keeps them, then theirs' new ones)
            let mut left: HashMap<&str, i64> = HashMap::new();
            let mut kept: Vec<&str> = Vec::new();
            for &r in &ro {
                let k = left.entry(r).or_insert_with(|| want(r));
                if *k > 0 {
                    *k -= 1;
                    kept.push(r);
                }
            }
            let mut extra: HashMap<&str, i64> = rt.iter().map(|r| (*r, (want(r) - n(&co, r)).max(0))).collect();
            let merged = order(&kept, &rt, &|r| r.to_string(), &|_| true, &mut |r| {
                extra.get_mut(r).is_some_and(|e| {
                    *e -= 1;
                    *e >= 0
                })
            });
            // (a table both sides keep sorted by a column, as the inventory is by its label: the merge too, as the step
            // that writes it would)
            let col = |r: &str, c: usize| r.split('\t').nth(c).unwrap_or("").to_string();
            let sorted_by = |rs: &[&str], c: usize| rs.windows(2).all(|w| col(w[0], c) <= col(w[1], c));
            let width = ro.first().map_or(0, |r| r.split('\t').count());
            let mut merged = merged;
            if let Some(c) = (0..width).find(|&c| ro.len() > 1 && rt.len() > 1 && sorted_by(&ro, c) && sorted_by(&rt, c)) {
                merged.sort_by_key(|r| col(r, c));
            }
            merged.into_iter().map(String::from).collect()
        }
        "counts" => {
            let parse = |rs: &[&str]| -> Result<BTreeMap<Vec<String>, i64>, String> {
                let mut m = BTreeMap::new();
                for r in rs {
                    let c: Vec<&str> = r.split('\t').collect();
                    let (key, n) = c.split_at(c.len() - 1);
                    let n: i64 = n[0].trim().parse().map_err(|_| format!("a row whose last column is no count: {r:?}"))?;
                    *m.entry(key.iter().map(|s| s.to_string()).collect()).or_default() += n;
                }
                Ok(m)
            };
            let (b, o, t) = (parse(&rb)?, parse(&ro)?, parse(&rt)?);
            let mut sum: BTreeMap<Vec<String>, i64> = BTreeMap::new();
            for (m, sign) in [(&o, 1), (&t, 1), (&b, -1)] {
                for (k, n) in m {
                    *sum.entry(k.clone()).or_default() += sign * n;
                }
            }
            sum.into_iter().filter(|(_, n)| *n > 0).map(|(k, n)| format!("{}\t{n}", k.join("\t"))).collect()
        }
        "cells" => {
            let keyed = |rs: &[&str]| -> HashMap<String, Vec<String>> { rs.iter().map(|r| (key(r), r.split('\t').map(String::from).collect())).collect() };
            let (b, o, t) = (keyed(&rb), keyed(&ro), keyed(&rt));
            let pick = |k: &str| -> Option<Vec<String>> {
                let (b, o, t) = (b.get(k), o.get(k), t.get(k));
                if o == b {
                    return t.cloned();
                }
                if t == b || o == t {
                    return o.cloned();
                }
                // (both changed it: column by column, the side that changed a column; both: theirs)
                let (Some(o), Some(t)) = (o, t) else { return o.or(t).cloned() };
                let empty = Vec::new();
                let b = b.unwrap_or(&empty);
                Some((0..o.len().max(t.len())).map(|c| {
                    let (bc, oc, tc) = (b.get(c), o.get(c), t.get(c));
                    if oc == bc || tc != bc { tc.or(oc) } else { oc }.cloned().unwrap_or_default()
                }).collect())
            };
            let merged = order(&ro, &rt, &key, &|r| pick(&key(r)).is_some(), &mut |r| !o.contains_key(&key(r)) && pick(&key(r)).is_some());
            merged.into_iter().filter_map(|r| pick(&key(r)).map(|c| c.join("\t"))).collect()
        }
        _ => return Err(format!("ounce-table={mode}: rows, counts or cells")),
    };
    let mut s: String = header.iter().map(|l| format!("{l}\n")).collect();
    for r in rows {
        s.push_str(&r);
        s.push('\n');
    }
    Ok(s)
}

/// a row's first column
fn key(r: &str) -> String {
    r.split('\t').next().unwrap_or("").to_string()
}

/// `ounce tool merge-table <base> <ours> <theirs> <path>`: git's merge driver (%O %A %B %P): the merge written over
/// ours, exit 0; else 1, the file left conflicted as git leaves one
pub fn merge_driver(args: &[String]) {
    let [base, ours, theirs, path] = args else { fail("tool merge-table <base> <ours> <theirs> <path> (git's %O %A %B %P)") };
    let attr = Command::new("git").args(["check-attr", "ounce-table", "--", path]).output().ok().map(|o| String::from_utf8_lossy(&o.stdout).into_owned()).unwrap_or_default();
    let mode = attr.trim().rsplit(": ").next().filter(|m| !matches!(*m, "unspecified" | "set" | "unset" | "")).unwrap_or("rows").to_string();
    let read = |p: &String| std::fs::read_to_string(p).unwrap_or_default();
    match merge(&mode, &read(base), &read(ours), &read(theirs)) {
        Ok(text) => {
            std::fs::write(ours, text).unwrap_or_else(|e| fail(format!("{ours}: {e}")));
            eprintln!("merge-table: {path} merged ({mode}; ounce regen checks it against the tree)");
        }
        Err(e) => {
            eprintln!("merge-table: {path}: {e}");
            std::process::exit(1);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::merge;

    const H: &str = "# written by a tool\nkind\tlabel\n";

    #[test]
    fn rows_merge_as_rows() {
        let base = format!("{H}a\t1\nc\t3\ne\t5\n");
        // (ours adds b and drops e; theirs changes c and adds d: lines in conflict, rows not)
        let ours = format!("{H}a\t1\nb\t2\nc\t3\n");
        let theirs = format!("{H}a\t1\nc\t33\nd\t4\ne\t5\n");
        assert_eq!(merge("rows", &base, &ours, &theirs).unwrap(), format!("{H}a\t1\nb\t2\nc\t33\nd\t4\n"));
        // (both add the same row: once)
        let both = format!("{H}a\t1\nc\t3\ne\t5\nf\t6\n");
        assert_eq!(merge("rows", &base, &both, &both).unwrap(), both);
    }

    #[test]
    fn rows_stay_sorted_by_the_column_both_sides_sort_by() {
        let base = "h\nx\ta\t1\nx\tc\t1\nx\te\t1\n";
        // (ours adds b; theirs changes c's last cell and adds d)
        let ours = "h\nx\ta\t1\nx\tb\t1\nx\tc\t1\nx\te\t1\n";
        let theirs = "h\nx\ta\t1\nx\tc\t2\nx\td\t1\nx\te\t1\n";
        assert_eq!(merge("rows", base, ours, theirs).unwrap(), "h\nx\ta\t1\nx\tb\t1\nx\tc\t2\nx\td\t1\nx\te\t1\n");
    }

    #[test]
    fn counts_add_both_changes() {
        let h = "mechanism\tsubsystem\tcount\n";
        let base = format!("{h}hook\tgsys\t2\nreplace\tagl\t10\n");
        let ours = format!("{h}hook\tgsys\t2\nreplace\tagl\t12\n");
        let theirs = format!("{h}code\tvfx\t1\nreplace\tagl\t11\n");
        assert_eq!(merge("counts", &base, &ours, &theirs).unwrap(), format!("{h}code\tvfx\t1\nreplace\tagl\t13\n"));
    }

    #[test]
    fn cells_by_key() {
        let h = "address\tname\towner\n";
        let base = format!("{h}100\tf\tgame\n200\tg\tgame\n");
        let ours = format!("{h}100\tf\tlibs\n200\tg\tgame\n");
        let theirs = format!("{h}100\tff\tgame\n150\th\tgame\n");
        assert_eq!(merge("cells", &base, &ours, &theirs).unwrap(), format!("{h}100\tff\tlibs\n150\th\tgame\n"));
    }
}
