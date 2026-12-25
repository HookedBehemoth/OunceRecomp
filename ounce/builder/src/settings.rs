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

/// The types a value can have: in a description, in C++, the size, the alignment. LIST and OBJECT are those of a class
const TYPES: [(&str, &str, u32, u32); 10] = [
    ("f32", "f32", 4, 4),
    ("s32", "s32", 4, 4),
    ("u32", "u32", 4, 4),
    ("u64", "u64", 8, 8),
    ("bool", "bool", 1, 1),
    ("enum", "s32", 4, 4),
    ("string", "const char*", 8, 8),
    ("Float2", "nn::util::Float2", 8, 4),
    ("Float3", "nn::util::Float3", 12, 4),
    ("Color", "nn::util::Float4", 16, 4),
];
/// `<class>[]`: agl::utl::ParamObjGroup
const LIST: (u32, u32) = (0x28, 8);
/// `<class>`: a pointer
const OBJECT: (u32, u32) = (8, 8);
/// Where the values start: after agl::utl::ParameterObjHeader (0x28 bytes) and 0x10 bytes more
const VALUES: u32 = 0x38;

type Line = usize;

#[derive(Debug)]
struct Value {
    line: Line,
    name: String,
    ty: String,
    comment: String,
}

#[derive(Debug)]
struct Class {
    line: Line,
    /// with its namespace: game::gfx::WaterFogParam
    name: String,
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
            (false, ["class", name, "{"]) => {
                classes.push(Class { line, name: name.to_string(), comment: std::mem::take(&mut comment), values: Vec::new() });
                open = true;
            }
            (true, ["}"]) => open = false,
            (true, [name, ty]) => {
                classes.last_mut().unwrap().values.push(Value { line, name: name.to_string(), ty: ty.to_string(), comment: note.to_string() });
            }
            (false, _) => return Err((line, format!("`{code}` is not `class <name> {{`"))),
            (true, _) => return Err((line, format!("`{code}` is not `<name> <type>`, nor the class's `}}`"))),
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

/// A value's type as C++: the member's, and what its accessor returns
fn cpp_type(ty: &str, space: &str) -> (String, String) {
    let cpp = if let Some((_, cpp, _, _)) = TYPES.iter().find(|t| t.0 == ty) {
        cpp.to_string()
    } else if let Some(element) = ty.strip_suffix("[]") {
        format!("agl::utl::ParamObjGroup<{}>", whole_name(element, space))
    } else {
        format!("const {}*", whole_name(ty, space))
    };
    let returned = if cpp.ends_with('*') { cpp.clone() } else { format!("const {cpp}&") };
    (cpp, returned)
}

fn size_and_alignment(ty: &str) -> (u32, u32) {
    match TYPES.iter().find(|t| t.0 == ty) {
        Some(t) => (t.2, t.3),
        None if ty.ends_with("[]") => LIST,
        None => OBJECT,
    }
}

/// Where the game has the class's values, by its own rule: the values with the largest alignment first, those of one
/// alignment by name (small and large letters alike); then a byte a value, in the class's order: whether the object sets
/// it (bit 0).
struct Places {
    /// each value's offset, in the class's order
    values: Vec<u32>,
    /// the first own byte
    own: u32,
    size: u32,
}

fn place(class: &Class) -> Places {
    let mut order: Vec<usize> = (0..class.values.len()).collect();
    order.sort_by_key(|&i| (std::cmp::Reverse(size_and_alignment(&class.values[i].ty).1), class.values[i].name.to_ascii_lowercase()));
    let (mut values, mut at) = (vec![0; order.len()], VALUES);
    for i in order {
        let (size, alignment) = size_and_alignment(&class.values[i].ty);
        values[i] = at.next_multiple_of(alignment);
        at = values[i] + size;
    }
    Places { values, own: at, size: (at + class.values.len() as u32).next_multiple_of(8) }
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
        let class_name = split_name(v.ty.trim_end_matches("[]")).1;
        if !TYPES.iter().any(|t| t.0 == v.ty) && !class_name.starts_with(|c: char| c.is_ascii_uppercase()) {
            let known: Vec<&str> = TYPES.iter().map(|t| t.0).collect();
            errors.push((v.line, format!("{} is no type ({}, a class, <class>[])", v.ty, known.join(", "))));
        }
    }
    errors
}

/// The class's struct
fn render(class: &Class) -> String {
    let (space, name) = split_name(&class.name);
    let mut o = format!("namespace {space} {{\n\n");
    let mut others: Vec<String> = class.values.iter().filter(|v| !TYPES.iter().any(|t| t.0 == v.ty)).map(|v| whole_name(v.ty.trim_end_matches("[]"), space)).collect();
    others.sort();
    others.dedup();
    let near = |other: &String| split_name(other).0 == space;
    for other in others.iter().filter(|o| near(o)) {
        let _ = writeln!(o, "struct {};", split_name(other).1);
    }
    if others.iter().any(near) {
        o.push('\n');
    }
    for c in &class.comment {
        let _ = writeln!(o, "/// {c}");
    }
    let _ = writeln!(o, "struct {name} : agl::utl::ParameterObjHeader {{");
    o.push_str("    // Each value: this object's if it sets the value, else its parent's\n");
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
    let _ = write!(
        o,
        "\n    /// The object that has what this one does not set: null for none\n    const {name}* GetParent() const {{ return agl::utl::GetParentObject(this, {{&s_pType, engine::pParamTypeVtable}}); }}\n\n    /// The game's type object of the class\n    __attribute__((weak)) static const void* s_pType;\n\nprivate:\n    u8 m_Reserved028[{:#x}]{{}};\n",
        VALUES - 0x28
    );
    // (the members in the order of their offsets; the asserts say that the compiler has them there, too)
    let places = place(class);
    let mut members: Vec<(u32, String, String)> = Vec::new();
    for (i, v) in class.values.iter().enumerate() {
        members.push((places.values[i], cpp_type(&v.ty, space).0, format!("m_{}", v.name)));
        members.push((places.own + i as u32, "u8".into(), format!("m_Own{}", v.name)));
    }
    members.sort();
    for (_, cpp, member) in &members {
        let _ = writeln!(o, "    {cpp} {member}{{}};");
    }
    let _ = write!(o, "\n    struct Layout;\n}};\nstatic_assert(sizeof({name}) == {:#x});\nstruct {name}::Layout {{\n", places.size);
    for (offset, _, member) in &members {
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

fn header(path: &str, classes: &[Class]) -> String {
    let mut o = format!(
        "// Made from libs/settings/{} by ounce tool settings: change that file, not this one.\n#pragma once\n\n#include \"agl/agl_Parameter.h\"\n#include \"engine/engine_Calls.h\"\n#include \"nn/util/util_MathTypes.h\"\n",
        Path::new(path).file_name().unwrap_or_default().to_string_lossy()
    );
    for class in classes {
        o.push('\n');
        o += &render(class);
    }
    o
}

/// The classes as rows: a class's place in its file, its name and its size, then a value a row: its place in the file, its
/// name, its type, its offset and its own byte's
fn rows(path: &str, classes: &[Class]) -> String {
    let mut o = String::new();
    for class in classes {
        let (places, space) = (place(class), split_name(&class.name).0);
        let _ = writeln!(o, "{path}:{}\t{}\t{:#x}", class.line, class.name, places.size);
        for (i, v) in class.values.iter().enumerate() {
            // (the image does not say whose objects a list has)
            let ty = if TYPES.iter().any(|t| t.0 == v.ty) { v.ty.clone() } else if v.ty.ends_with("[]") { "[]".into() } else { whole_name(&v.ty, space) };
            let _ = writeln!(o, "{path}:{}\t{}\t{ty}\t{:#x}\t{:#x}", v.line, v.name, places.values[i], places.own + i as u32);
        }
    }
    o
}

pub fn command(args: &[String]) -> Result<(), String> {
    let classes = |p: &String| -> Result<Vec<Class>, String> {
        let text = std::fs::read_to_string(p).map_err(|e| format!("{p}: {e}"))?;
        read(p, &text).map_err(|e| e.join("\n"))
    };
    match args {
        [layout, files @ ..] if layout == "--layout" => {
            for f in files {
                print!("{}", rows(f, &classes(f)?));
            }
            Ok(())
        }
        [input, flag, out] if flag == "--out" => {
            let text = header(input, &classes(input)?);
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

    const FOG: &str = "/// A fog\nclass a::Fog {\n  Kind enum // which\n  bOn bool\n  Aon bool\n  Next Fog\n  SSDist f32\n  Sound f32\n  Parts b::Part[]\n}\n";

    #[test]
    fn values_are_by_alignment_then_by_name_whatever_the_case() {
        let c = read("Fog.settings", FOG).unwrap();
        assert_eq!(
            rows("Fog.settings", &c),
            "Fog.settings:2\ta::Fog\t0x80\n\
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
    fn a_header_has_the_accessors_and_the_layout() {
        let h = header("x/Fog.settings", &read("", FOG).unwrap());
        for s in [
            "/// A fog\nstruct Fog : agl::utl::ParameterObjHeader {",
            "    /// which\n    const s32& Kind() const {\n        const Fog* pParent = m_OwnKind & 1 ? nullptr : GetParent();\n        return pParent ? pParent->Kind() : m_Kind;\n",
            "const a::Fog* Next() const {",
            "    u8 m_Reserved028[0x10]{};\n    const a::Fog* m_Next{};\n    agl::utl::ParamObjGroup<b::Part> m_Parts{};\n    s32 m_Kind{};\n    f32 m_Sound{};\n",
            "static_assert(sizeof(Fog) == 0x80);",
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
                "Fog.settings:2: int is no type (f32, s32, u32, u64, bool, enum, string, Float2, Float3, Color, a class, <class>[])",
                "Fog.settings:4: Next is here twice",
            ]
        );
        assert_eq!(errors("class a::Fog {\n  Kind an enum\n}\n"), ["Fog.settings:2: `Kind an enum` is not `<name> <type>`, nor the class's `}`"]);
        assert_eq!(errors("class a::Fog {\n"), ["Fog.settings:1: the class has no `}`"]);
        assert_eq!(errors("class Fog {\n}\n"), ["Fog.settings:1: Fog is named without its namespace"]);
    }
}
