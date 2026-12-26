//! games/<game>/labels.txt, the names of the game's functions: `<8 hex digits> <name> [# note]` a line. The name is a
//! label of ours (`actor_judge_step`), or the C++ name of the declaration for a function that libs or hrhost replaces or
//! calls (`agl::DrawHolder::SetRecordingMode`), with its parameters where the name alone is not one function
//! (`agl::record::Barrier(agl::DrawHolder &, unsigned int)`). vtables.txt has the same form.

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Label {
    pub address: u64,
    pub name: String,
    pub note: String,
}

impl Label {
    /// the name without its parameters
    pub fn bare(&self) -> &str {
        self.name.split('(').next().unwrap()
    }
    pub fn is_cpp(&self) -> bool {
        self.name.contains("::")
    }
}

fn well_formed(name: &str) -> bool {
    let word = |w: &str| w.starts_with(|c: char| c.is_ascii_alphabetic() || c == '_') && w.chars().all(|c| c.is_ascii_alphanumeric() || c == '_');
    let (bare, parameters) = name.split_at(name.find('(').unwrap_or(name.len()));
    if !bare.contains("::") {
        return parameters.is_empty() && word(bare) && !bare.starts_with('_') && !bare.contains(|c: char| c.is_ascii_uppercase());
    }
    bare.split("::").all(word) && (parameters.is_empty() || parameters.trim_end_matches(" const").ends_with(')'))
}

/// A label file's lines. An address stands once, and so does a label; a C++ name may stand at several addresses (one
/// function of libs in the place of several: ounce tool boundary checks that)
pub fn parse(text: &str) -> Result<Vec<Label>, String> {
    let mut labels: Vec<Label> = Vec::new();
    let (mut addresses, mut names) = (std::collections::HashSet::new(), std::collections::HashSet::new());
    for (n, line) in text.lines().enumerate() {
        let (body, note) = line.split_once('#').unwrap_or((line, ""));
        if body.trim().is_empty() {
            continue;
        }
        let label = body.trim().split_once(char::is_whitespace).filter(|(a, _)| a.len() == 8).and_then(|(a, name)| {
            Some(Label { address: u64::from_str_radix(a, 16).ok()?, name: name.trim().into(), note: note.trim().into() }).filter(|l| well_formed(&l.name))
        });
        let Some(label) = label else { return Err(format!("line {}: not '<8 hex digits> <label or C++ name> [# note]': {line:?}", n + 1)) };
        if !addresses.insert(label.address) || (!names.insert(label.name.clone()) && !label.is_cpp()) {
            return Err(format!("line {}: an address or a label listed twice: {line:?}", n + 1));
        }
        labels.push(label);
    }
    Ok(labels)
}

pub fn read(path: &std::path::Path) -> Result<Vec<Label>, String> {
    std::fs::read_to_string(path).map_err(|e| e.to_string()).and_then(|t| parse(&t)).map_err(|e| format!("{}: {e}", path.display()))
}

/// The lines of a label or of a C++ name; a name without parameters is an error that lists its overloads
pub fn named<'a>(labels: &'a [Label], text: &str) -> Result<Vec<&'a Label>, String> {
    let mut found: Vec<&Label> = labels.iter().filter(|l| l.name == text).collect();
    if found.is_empty() {
        found = labels.iter().filter(|l| l.bare() == text).collect();
        if found.len() > 1 {
            return Err(format!("{text} is one of\n  {}", found.iter().map(|l| l.name.as_str()).collect::<Vec<_>>().join("\n  ")));
        }
    }
    Ok(found)
}

/// The functions `text` names: an address (0x..., f_...), a label, or a C++ name (each address it stands at)
pub fn find(labels: &[Label], text: &str) -> Result<Vec<u64>, String> {
    let found = named(labels, text)?;
    if found.is_empty() {
        let digits = text.strip_prefix("0x").or_else(|| text.strip_prefix("f_")).unwrap_or(text);
        return u64::from_str_radix(digits, 16).map(|a| vec![a]).map_err(|_| format!("{text}: no address, and no name in labels.txt"));
    }
    Ok(found.iter().map(|l| l.address).collect())
}

/// find() where one function is wanted
pub fn find_one(labels: &[Label], text: &str) -> Result<u64, String> {
    match find(labels, text)?[..] {
        [a] => Ok(a),
        ref all => Err(format!("{text} stands for {}: give the address", all.iter().map(|a| format!("f_{a:08x}")).collect::<Vec<_>>().join(", "))),
    }
}

/// A list's names: split at the commas outside parentheses
pub fn split(list: &str) -> Vec<&str> {
    let mut depth = 0;
    list.split(|c| {
        depth += i32::from(c == '(') - i32::from(c == ')');
        c == ',' && depth == 0
    })
    .map(str::trim)
    .filter(|l| !l.is_empty())
    .collect()
}

/// The name as part of a C identifier or a file's name: `agl_DrawHolder_SetRecordingMode` (f_<it> is the image header's
/// name of the function, IMAGE_FN)
pub fn identifier(name: &str) -> String {
    name.split(|c: char| !c.is_ascii_alphanumeric() && c != '_').filter(|w| !w.is_empty()).collect::<Vec<_>>().join("_")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_of_a_label_file() {
        let labels = parse("# x\n80001000 heap_get  # the heap\n80002000 a::B::C\n80003000 a::D(a::B &, int) const\n80004000 a::D(int)\n80005000 a::Two # x\n80006000 a::Two\n").unwrap();
        assert_eq!((labels[0].name.as_str(), labels[0].note.as_str(), labels[2].bare()), ("heap_get", "the heap", "a::D"));
        for (text, want) in [("heap_get", 0x80001000), ("a::B::C", 0x80002000), ("a::D(int)", 0x80004000), ("0x80007000", 0x80007000), ("f_80007000", 0x80007000)] {
            assert_eq!(find_one(&labels, text), Ok(want), "{text}");
        }
        assert_eq!(find(&labels, "a::Two"), Ok(vec![0x80005000, 0x80006000]));
        assert!(find_one(&labels, "a::Two").unwrap_err().contains("f_80005000, f_80006000"));
        assert_eq!(find(&labels, "a::D").unwrap_err(), "a::D is one of\n  a::D(a::B &, int) const\n  a::D(int)");
        assert!(find(&labels, "heap_put").unwrap_err().contains("no name in labels.txt"));
        for bad in ["8000100 x", "80001000 Upper", "80001000 two words", "80001000 a::", "80001000 a::B(int", "80001000 x\n80001000 y", "80001000 x\n80002000 x"] {
            assert!(parse(bad).is_err(), "{bad}");
        }
        assert_eq!(split("a, b::C(int, d),e"), ["a", "b::C(int, d)", "e"]);
        assert_eq!(identifier("a::D(a::B &, int) const"), "a_D_a_B_int_const");
    }
}
