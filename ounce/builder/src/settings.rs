//! `ounce tool settings`: a settings class's C++ from its description, libs/settings/<Class>.settings (the language is
//! in libs/README.md, "The game's settings").
//!
//! libs/settings/WaterFogParam.settings gives settings/WaterFogParam.h in libs' build folder (libs/settings/meson.build):
//! the struct with the game's layout, and an accessor a value that does what the game's getter does. Where the game has a
//! value follows from the class's names and types (`place`). `--layout` prints that: `re settings check` holds it against
//! the game's image (ounce lint).

use std::fmt::Write as _;
use std::path::Path;

const USAGE: &str = "tool settings <file.settings> --out <file.h> | tool settings --layout <file.settings>...";

/// The types a value can have besides a class: in a description, in C++, the size, the alignment
const TYPES: [(&str, &str, u32, u32); 14] = [
    ("f32", "f32", 4, 4),
    ("Degree", "agl::utl::Degree", 4, 4),
    ("s32", "s32", 4, 4),
    ("u32", "u32", 4, 4),
    ("u64", "u64", 8, 8),
    ("bool", "bool", 1, 1),
    ("enum", "s32", 4, 4),
    ("string", "const char*", 8, 8),
    ("Float2", "nn::util::Float2", 8, 4),
    ("Float3", "nn::util::Float3", 12, 4),
    ("Color", "nn::util::Float4", 16, 4),
    ("Int2", "agl::utl::ParamInt2", 8, 4),
    ("Int3", "agl::utl::ParamInt3", 12, 4),
    ("Curve", "agl::utl::ParameterCurve", 0x20, 8),
];
/// Where the values of a class that extends none start: after agl::utl::ParameterObjHeader (0x28 bytes) and 0x10 more
const VALUES: u32 = 0x38;

/// A value's type, as `ty` says it: what it is made of, how
#[derive(Clone, Copy)]
enum Shape {
    /// a type of TYPES
    Plain(&'static str, u32, u32),
    /// `<class>`: an object of the class
    Object,
    /// `<type or class>[]`
    List,
    /// `<type or class>[name]`: by the hash of a name
    Map,
    /// `enum[<count>]`: a number for each of an enum's values
    Table(u32),
}

type Line = usize;

#[derive(Debug)]
struct Value {
    line: Line,
    name: String,
    ty: String,
    /// what a new object has, as C++ ({} without one)
    default: String,
    comment: String,
}

#[derive(Debug)]
struct Class {
    line: Line,
    /// with its namespace: game::gfx::WaterFogParam
    name: String,
    /// the class it extends, whole
    base: Option<String>,
    comment: Vec<String>,
    values: Vec<Value>,
}

/// The description's classes
fn parse(text: &str) -> Result<Vec<Class>, (Line, String)> {
    let (mut classes, mut comment, mut open) = (Vec::<Class>::new(), Vec::new(), false);
    for (i, raw) in text.lines().enumerate() {
        let (line, raw) = (i + 1, raw.trim());
        if let Some(c) = raw.strip_prefix("///") {
            comment.push(c.trim().to_string());
            continue;
        }
        let (code, note) = raw.split_once("//").map_or((raw, ""), |(a, b)| (a.trim(), b.trim()));
        let words: Vec<&str> = code.split_whitespace().collect();
        match (open, words.as_slice()) {
            (_, []) => {}
            (false, ["class", name, rest @ .., "{"]) if matches!(rest, [] | [":", _]) => {
                let base = rest.get(1).map(|b| whole_name(b, split_name(name).0));
                classes.push(Class { line, name: name.to_string(), base, comment: std::mem::take(&mut comment), values: Vec::new() });
                open = true;
            }
            (true, ["}"]) => open = false,
            (true, [name, ty, default @ ..]) if matches!(default, [] | ["=", _]) => {
                let default = default.get(1).map_or(String::new(), |d| if *ty == "f32" && d.contains('.') { format!("{d}f") } else { d.to_string() });
                classes.last_mut().unwrap().values.push(Value { line, name: name.to_string(), ty: ty.to_string(), default, comment: note.to_string() });
            }
            (false, _) => return Err((line, format!("`{code}` is not `class <name> {{`, nor `class <name> : <class> {{`"))),
            (true, _) => return Err((line, format!("`{code}` is not `<name> <type>`, nor `<name> <type> = <number>`, nor the class's `}}`"))),
        }
    }
    if open {
        return Err((text.lines().count(), "the class has no `}`".into()));
    }
    Ok(classes)
}

fn split_name(name: &str) -> (&str, &str) {
    name.rsplit_once("::").unwrap_or(("", name))
}

/// A class named in the namespace `space`, whole
fn whole_name(name: &str, space: &str) -> String {
    if name.contains("::") { name.into() } else { format!("{space}::{name}") }
}

/// What a type says: its element (itself without brackets) and its shape
fn shape(ty: &str) -> (&str, Shape) {
    let (element, brackets) = ty.split_once('[').map_or((ty, None), |(e, b)| (e, b.strip_suffix(']')));
    let shape = match brackets {
        Some("") => Shape::List,
        Some("name") => Shape::Map,
        Some(count) if element == "enum" => count.strip_prefix("0x").and_then(|h| u32::from_str_radix(h, 16).ok()).map_or(Shape::Object, Shape::Table),
        Some(_) => Shape::Object,
        None => TYPES.iter().find(|t| t.0 == ty).map_or(Shape::Object, |t| Shape::Plain(t.1, t.2, t.3)),
    };
    (element, shape)
}

/// The class a type names, whole
fn class_of(ty: &str, space: &str) -> Option<String> {
    let element = shape(ty).0;
    (!TYPES.iter().any(|t| t.0 == element)).then(|| whole_name(element, space))
}

/// A value's type as C++: the member's, and what its accessor returns
fn cpp_type(ty: &str, space: &str) -> (String, String) {
    let (element, shape) = shape(ty);
    let element = class_of(ty, space).ok_or_else(|| TYPES.iter().find(|t| t.0 == element).unwrap().1);
    let cpp = match (shape, element) {
        (Shape::Plain(cpp, ..), _) => cpp.to_string(),
        (Shape::Object, e) => format!("const {}*", e.unwrap_or_default()),
        (Shape::List, Ok(class)) => format!("agl::utl::ParamObjGroup<{class}>"),
        (Shape::List, Err(value)) => format!("agl::utl::ParamValueList<{value}>"),
        (Shape::Map, Ok(class)) => format!("agl::utl::ParamMap<const {class}*>"),
        (Shape::Map, Err(value)) => format!("agl::utl::ParamMap<{value}>"),
        (Shape::Table(count), _) => format!("agl::utl::ParamEnumTable<{count:#x}>"),
    };
    let returned = if cpp.ends_with('*') { cpp.clone() } else { format!("const {cpp}&") };
    (cpp, returned)
}

fn size_and_alignment(ty: &str) -> (u32, u32) {
    match shape(ty).1 {
        Shape::Plain(_, size, alignment) => (size, alignment),
        Shape::Object => (8, 8),
        Shape::List => (0x28, 8),
        Shape::Map => (0x38, 8),
        Shape::Table(count) => (0x18 + 8 * count, 8),
    }
}

/// Where the game has the class's own values, by its own rule: the values with the largest alignment first, those of one
/// alignment by name (small and large letters alike); then a byte a value, in the class's order: whether the object sets
/// it (bit 0). A class that extends another goes on where the other's own bytes end.
struct Places {
    /// each value's offset, in the class's order
    values: Vec<u32>,
    /// the first own byte, and the end
    own: u32,
    end: u32,
}

impl Places {
    fn size(&self) -> u32 {
        self.end.next_multiple_of(8)
    }
}

/// `bases`: the classes it extends, the nearest first
fn place(class: &Class, bases: &[Class]) -> Places {
    let start = bases.split_first().map_or(VALUES, |(base, rest)| place(base, rest).end);
    let mut order: Vec<usize> = (0..class.values.len()).collect();
    order.sort_by_key(|&i| (std::cmp::Reverse(size_and_alignment(&class.values[i].ty).1), class.values[i].name.to_ascii_lowercase()));
    let (mut values, mut at) = (vec![0; order.len()], start);
    for i in order {
        let (size, alignment) = size_and_alignment(&class.values[i].ty);
        values[i] = at.next_multiple_of(alignment);
        at = values[i] + size;
    }
    Places { values, own: at, end: at + class.values.len() as u32 }
}

/// What is wrong in the class whatever the game has
fn check(class: &Class) -> Vec<(Line, String)> {
    let (mut errors, mut seen) = (Vec::new(), std::collections::BTreeSet::new());
    if !class.name.contains("::") {
        errors.push((class.line, format!("{} is named without its namespace", class.name)));
    }
    for v in &class.values {
        if !seen.insert(&v.name) {
            errors.push((v.line, format!("{} is here twice", v.name)));
        }
        // (a class's name starts with a capital letter)
        let (element, shape) = shape(&v.ty);
        let is_class = split_name(element).1.starts_with(|c: char| c.is_ascii_uppercase());
        let known = TYPES.iter().any(|t| t.0 == element);
        if !(known || is_class) || (v.ty.contains('[') && matches!(shape, Shape::Object)) {
            let types: Vec<&str> = TYPES.iter().map(|t| t.0).collect();
            errors.push((v.line, format!("{} is no type ({}, a class; <type>[], <type>[name], enum[0x<count>])", v.ty, types.join(", "))));
        }
    }
    errors
}

/// The class's struct; `bases`: the classes it extends, the nearest first
fn render(class: &Class, bases: &[Class]) -> String {
    let (space, name) = split_name(&class.name);
    let mut o = String::new();
    let mut others: Vec<String> = class.values.iter().filter_map(|v| class_of(&v.ty, space)).collect();
    others.sort();
    others.dedup();
    let near = |other: &String| split_name(other).0 == space;
    // (the classes of other namespaces, sorted: those of one follow one another)
    let far: Vec<&String> = others.iter().filter(|o| !near(o)).collect();
    for group in far.chunk_by(|a, b| split_name(a).0 == split_name(b).0) {
        let _ = writeln!(o, "namespace {} {{", split_name(group[0]).0);
        for other in group {
            let _ = writeln!(o, "struct {};", split_name(other).1);
        }
        let _ = writeln!(o, "}}  // namespace {}\n", split_name(group[0]).0);
    }
    let _ = write!(o, "namespace {space} {{\n\n");
    for other in others.iter().filter(|o| near(o)) {
        let _ = writeln!(o, "struct {};", split_name(other).1);
    }
    if others.iter().any(near) {
        o.push('\n');
    }
    for c in &class.comment {
        let _ = writeln!(o, "/// {c}");
    }
    let _ = writeln!(o, "struct {name} : {} {{", class.base.as_deref().unwrap_or("agl::utl::ParameterObjHeader"));
    if !class.values.is_empty() {
        o.push_str("    // Each value: this object's if it sets the value, else its parent's\n");
    }
    for v in &class.values {
        let (_, returned) = cpp_type(&v.ty, space);
        let n = &v.name;
        o.push('\n');
        if !v.comment.is_empty() {
            let _ = writeln!(o, "    /// {}", v.comment);
        }
        let _ = write!(
            o,
            "    {returned} {n}() const {{\n        const {name}* pParent = m_Own{n} & 1 ? nullptr : GetParent();\n        return pParent ? pParent->{n}() : m_{n};\n    }}\n"
        );
    }
    // (the types of the classes that extend one have its table of virtual functions, which looks for it, too)
    let table = if class.base.is_some() { "s_pTypeVtable" } else { "engine::pParamTypeVtable" };
    let _ = write!(
        o,
        "\n    /// The object that has what this one does not set: null for none\n    const {name}* GetParent() const {{ return agl::utl::GetParentObject(this, GetType()); }}\n\n    /// The game's type object of the class, which its casts compare\n    static agl::utl::ParameterTypeId GetType() {{ return {{&s_pType, {table}}}; }}\n    __attribute__((weak)) static const void* s_pType;\n"
    );
    if class.base.is_some() {
        o.push_str("    __attribute__((weak)) static const void* const s_pTypeVtable[];\n");
    }
    o.push_str("\nprivate:\n");
    if class.base.is_none() {
        let _ = writeln!(o, "    u8 m_Reserved028[{:#x}]{{}};", VALUES - 0x28);
    }
    // (the members in the order of their offsets; the asserts say that the compiler has them there, too)
    let places = place(class, bases);
    let mut members: Vec<(u32, String, String, &str)> = Vec::new();
    for (i, v) in class.values.iter().enumerate() {
        members.push((places.values[i], cpp_type(&v.ty, space).0, format!("m_{}", v.name), &v.default));
        members.push((places.own + i as u32, "u8".into(), format!("m_Own{}", v.name), ""));
    }
    members.sort();
    for (_, cpp, member, default) in &members {
        let _ = writeln!(o, "    {cpp} {member}{{{default}}};");
    }
    let _ = write!(o, "\n    struct Layout;\n}};\nstatic_assert(sizeof({name}) == {:#x});\nstruct {name}::Layout {{\n", places.size());
    for (offset, _, member, _) in &members {
        let _ = writeln!(o, "    static_assert(NN_OFFSETOF({name}, {member}) == {offset:#x});");
    }
    let _ = write!(o, "}};\n\n}}  // namespace {space}\n");
    o
}

/// A description's classes, or its errors, each `<file>:<line>: <what>`
fn read(path: &str, text: &str) -> Result<Vec<Class>, Vec<String>> {
    let at = |(line, what): (Line, String)| format!("{path}:{line}: {what}");
    let classes = parse(text).map_err(|e| vec![at(e)])?;
    let errors: Vec<String> = classes.iter().flat_map(check).map(at).collect();
    if errors.is_empty() { Ok(classes) } else { Err(errors) }
}

/// The classes a class extends, the nearest first: each in the file of its name in the same folder
fn bases(class: &Class, folder: &Path) -> Result<Vec<Class>, Vec<String>> {
    let Some(base) = &class.base else { return Ok(Vec::new()) };
    let path = folder.join(format!("{}.settings", split_name(base).1));
    let text = std::fs::read_to_string(&path).map_err(|e| vec![format!("{} extends {base}: {}: {e}", class.name, path.display())])?;
    let found = read(&path.to_string_lossy(), &text)?.into_iter().find(|c| c.name == *base);
    let found = found.ok_or_else(|| vec![format!("{} extends {base}, which {} does not have", class.name, path.display())])?;
    let mut all = bases(&found, folder)?;
    all.insert(0, found);
    Ok(all)
}

fn header(path: &Path, classes: &[Class]) -> Result<String, Vec<String>> {
    let mut o = format!(
        "// Made from libs/settings/{} by ounce tool settings: change that file, not this one.\n#pragma once\n\n#include \"agl/agl_Parameter.h\"\n#include \"engine/engine_Calls.h\"\n#include \"nn/util/util_MathTypes.h\"\n",
        path.file_name().unwrap_or_default().to_string_lossy()
    );
    for base in classes.iter().filter_map(|c| c.base.as_ref()) {
        let _ = writeln!(o, "#include \"settings/{}.h\"", split_name(base).1);
    }
    for class in classes {
        o.push('\n');
        o += &render(class, &bases(class, path.parent().unwrap_or(Path::new("")))?);
    }
    Ok(o)
}

/// The classes as rows: a class's place in its file, its name, the class it extends and its size, then a row for each of
/// its own values: its place in the file, its name, its type, its offset and its own byte's
fn rows(path: &Path, classes: &[Class]) -> Result<String, Vec<String>> {
    let (mut o, file) = (String::new(), path.display());
    for class in classes {
        let (places, space) = (place(class, &bases(class, path.parent().unwrap_or(Path::new("")))?), split_name(&class.name).0);
        let _ = writeln!(o, "{file}:{}\t{}\t{}\t{:#x}", class.line, class.name, class.base.as_deref().unwrap_or("-"), places.size());
        for (i, v) in class.values.iter().enumerate() {
            // (the image does not say what a list, a map or a table has)
            let ty = match shape(&v.ty).1 {
                Shape::Plain(..) => v.ty.clone(),
                Shape::Object => class_of(&v.ty, space).unwrap_or_default(),
                _ => "[]".into(),
            };
            let _ = writeln!(o, "{file}:{}\t{}\t{ty}\t{:#x}\t{:#x}", v.line, v.name, places.values[i], places.own + i as u32);
        }
    }
    Ok(o)
}

pub fn command(args: &[String]) -> Result<(), String> {
    let classes = |p: &String| -> Result<Vec<Class>, String> {
        let text = std::fs::read_to_string(p).map_err(|e| format!("{p}: {e}"))?;
        read(p, &text).map_err(|e| e.join("\n"))
    };
    match args {
        [layout, files @ ..] if layout == "--layout" => {
            for f in files {
                print!("{}", rows(Path::new(f), &classes(f)?).map_err(|e| e.join("\n"))?);
            }
            Ok(())
        }
        [input, flag, out] if flag == "--out" => {
            let text = header(Path::new(input), &classes(input)?).map_err(|e| e.join("\n"))?;
            // (left alone when it is the same: what includes it does not compile again)
            if std::fs::read_to_string(out).ok().as_deref() != Some(text.as_str()) {
                std::fs::write(out, text).map_err(|e| format!("{out}: {e}"))?;
            }
            Ok(())
        }
        _ => Err(USAGE.into()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const FOG: &str = "/// A fog\nclass a::Fog {\n  Kind enum // which\n  bOn bool\n  Aon bool\n  Next Fog\n  SSDist f32 = 2.5\n  Sound f32\n  Parts b::Part[]\n}\n";

    #[test]
    fn values_are_by_alignment_then_by_name_whatever_the_case() {
        let c = read("Fog.settings", FOG).unwrap();
        assert_eq!(
            rows(Path::new("Fog.settings"), &c).unwrap(),
            "Fog.settings:2\ta::Fog\t-\t0x80\n\
             Fog.settings:3\tKind\tenum\t0x68\t0x76\n\
             Fog.settings:4\tbOn\tbool\t0x75\t0x77\n\
             Fog.settings:5\tAon\tbool\t0x74\t0x78\n\
             Fog.settings:6\tNext\ta::Fog\t0x38\t0x79\n\
             Fog.settings:7\tSSDist\tf32\t0x70\t0x7a\n\
             Fog.settings:8\tSound\tf32\t0x6c\t0x7b\n\
             Fog.settings:9\tParts\t[]\t0x40\t0x7c\n"
        );
    }

    #[test]
    fn a_class_goes_on_where_the_one_it_extends_ends() {
        let folder = std::env::temp_dir().join(format!("ounce-settings-{}", std::process::id()));
        std::fs::create_dir_all(&folder).unwrap();
        std::fs::write(folder.join("Fog.settings"), "class a::Fog {\n  Names string[]\n  Parts Part[name]\n  Kinds enum[0x3]\n  Size Int3\n}\n").unwrap();
        let c = read("Mist.settings", "class a::Mist : Fog {\n  On bool\n}\n").unwrap();
        let (r, h) = (rows(&folder.join("Mist.settings"), &c), header(&folder.join("Mist.settings"), &c));
        std::fs::remove_dir_all(&folder).unwrap();
        // (0x38: a table of 0x30 bytes, a list of 0x28, a map of 0x38, 12 bytes, 4 own bytes)
        assert!(r.unwrap().contains("\ta::Mist\ta::Fog\t0xe0\n"));
        let h = h.unwrap();
        for s in ["#include \"settings/Fog.h\"\n", "struct Mist : a::Fog {", "return {&s_pType, s_pTypeVtable};", "NN_OFFSETOF(Mist, m_On) == 0xd8", "sizeof(Mist) == 0xe0"] {
            assert!(h.contains(s), "{s}\nis not in\n{h}");
        }
    }

    #[test]
    fn a_header_has_the_accessors_and_the_layout() {
        let h = header(Path::new("x/Fog.settings"), &read("", FOG).unwrap()).unwrap();
        for s in [
            "/// A fog\nstruct Fog : agl::utl::ParameterObjHeader {",
            "    /// which\n    const s32& Kind() const {\n        const Fog* pParent = m_OwnKind & 1 ? nullptr : GetParent();\n        return pParent ? pParent->Kind() : m_Kind;\n",
            "const a::Fog* Next() const {",
            "    u8 m_Reserved028[0x10]{};\n    const a::Fog* m_Next{};\n    agl::utl::ParamObjGroup<b::Part> m_Parts{};\n    s32 m_Kind{};\n    f32 m_Sound{};\n",
            "static_assert(sizeof(Fog) == 0x80);",
            "    f32 m_SSDist{2.5f};\n",
            "static_assert(NN_OFFSETOF(Fog, m_OwnParts) == 0x7c);",
        ] {
            assert!(h.contains(s), "{s}\nis not in\n{h}");
        }
    }

    #[test]
    fn a_mistake_is_an_error_at_its_line() {
        let errors = |text: &str| read("Fog.settings", text).unwrap_err();
        assert_eq!(
            errors("class a::Fog {\n  Kind int\n  Next Fog\n  Next Fog\n}\n"),
            [
                "Fog.settings:2: int is no type (f32, Degree, s32, u32, u64, bool, enum, string, Float2, Float3, Color, Int2, Int3, Curve, a class; <type>[], <type>[name], enum[0x<count>])",
                "Fog.settings:4: Next is here twice",
            ]
        );
        assert_eq!(errors("class a::Fog {\n  Kind an enum\n}\n"), ["Fog.settings:2: `Kind an enum` is not `<name> <type>`, nor `<name> <type> = <number>`, nor the class's `}`"]);
        assert_eq!(errors("class a::Fog {\n"), ["Fog.settings:1: the class has no `}`"]);
        assert_eq!(errors("class Fog {\n}\n"), ["Fog.settings:1: Fog is named without its namespace"]);
    }
}
