//! `ounce tool settings`: a settings class's C++ from its description, libs/settings/<Class>.settings (the language is
//! in libs/README.md, "The game's settings"), and the layout table beside it, layout.tsv (tools/re/settings.py).
//!
//! libs/settings/WaterFogParam.settings gives settings/WaterFogParam.h in libs' build folder (libs/meson.build): the
//! struct with the game's layout, and an accessor a value that does what the game's getter does. A name the table does
//! not have, a type that differs, a value left out: an error at the description's line.

use std::fmt::Write as _;
use std::path::Path;

const USAGE: &str = "tool settings <file.settings> --layout <layout.tsv> --image-names <image_symbols.h> --out <file.h>";

/// The types a value can have besides another class: in a description, in C++, its size
const TYPES: [(&str, &str, u32); 10] = [
    ("f32", "f32", 4),
    ("s32", "s32", 4),
    ("u32", "u32", 4),
    ("u64", "u64", 8),
    ("bool", "bool", 1),
    ("enum", "s32", 4),
    ("string", "const char*", 8),
    ("Float2", "nn::util::Float2", 8),
    ("Float3", "nn::util::Float3", 12),
    ("Color", "nn::util::Float4", 16),
];
/// agl::utl::ParameterObjHeader's size: where a class's own bytes start
const HEADER_SIZE: u32 = 0x28;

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

/// A class of the layout table
#[derive(Debug)]
struct Layout {
    name: String,
    size: u32,
    type_object: String,
    values: Vec<Place>,
}

#[derive(Debug)]
struct Place {
    name: String,
    ty: String,
    offset: u32,
    own: u32,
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

/// The layout table's classes
fn parse_layout(text: &str) -> Result<Vec<Layout>, (Line, String)> {
    let number = |s: &str| s.strip_prefix("0x").and_then(|h| u32::from_str_radix(h, 16).ok()).unwrap_or(0);
    let mut out = Vec::<Layout>::new();
    for (i, l) in text.lines().enumerate().filter(|(_, l)| !l.starts_with('#')) {
        match (l.split('\t').collect::<Vec<_>>().as_slice(), out.last_mut()) {
            (["", name, ty, offset, own], Some(class)) => {
                class.values.push(Place { name: name.to_string(), ty: ty.to_string(), offset: number(offset), own: number(own) });
            }
            ([name, size, type_object], _) => {
                out.push(Layout { name: name.to_string(), size: number(size), type_object: type_object.to_string(), values: Vec::new() });
            }
            _ => return Err((i + 1, "not a row of the layout table".into())),
        }
    }
    Ok(out)
}

fn split_name(name: &str) -> (&str, &str) {
    name.rsplit_once("::").unwrap_or(("", name))
}

/// A class named in the namespace `space`, whole
fn whole_name(name: &str, space: &str) -> String {
    if name.contains("::") { name.into() } else { format!("{space}::{name}") }
}

/// A value's type as C++: the member's, what its accessor returns, the size
fn cpp_type(ty: &str, space: &str) -> (String, String, u32) {
    if let Some((_, cpp, size)) = TYPES.iter().find(|t| t.0 == ty) {
        let returned = if cpp.ends_with('*') { cpp.to_string() } else { format!("const {cpp}&") };
        (cpp.to_string(), returned, *size)
    } else if let Some(element) = ty.strip_suffix("[]") {
        let cpp = format!("agl::utl::ParamObjGroup<{}>", whole_name(element, space));
        (cpp.clone(), format!("const {cpp}&"), 0x20)
    } else {
        let cpp = format!("const {}*", whole_name(ty, space));
        (cpp.clone(), cpp, 8)
    }
}

/// What of the class is not as the layout table has it
fn check(class: &Class, layout: Option<&Layout>, image_names: &str) -> Vec<(Line, String)> {
    let Some(layout) = layout else {
        return vec![(class.line, format!("the layout table has no {}: re --game oot settings table", class.name))];
    };
    let (space, _) = split_name(&class.name);
    let (mut errors, mut seen) = (Vec::new(), std::collections::BTreeSet::new());
    let alias = format!("IMAGE_ALIAS({}, {}::s_pType);", layout.type_object, class.name);
    if !image_names.contains(&alias) {
        errors.push((class.line, format!("games/oot/patches/image_symbols.h has no {alias}")));
    }
    for v in &class.values {
        if !seen.insert(&v.name) {
            errors.push((v.line, format!("{} is here twice", v.name)));
        }
        let Some(place) = layout.values.iter().find(|p| p.name == v.name) else {
            errors.push((v.line, format!("{} has no value {}", class.name, v.name)));
            continue;
        };
        // (of a list the image does not say whose objects it has)
        let known = TYPES.iter().any(|t| t.0 == v.ty);
        let ty = if known { v.ty.clone() } else if v.ty.ends_with("[]") { "[]".into() } else { whole_name(&v.ty, space) };
        if ty != place.ty {
            errors.push((v.line, format!("{} is {} in the game, not {}", v.name, if place.ty == "[]" { "a list (<class>[])" } else { &place.ty }, v.ty)));
        }
    }
    let missing: Vec<&str> = layout.values.iter().filter(|p| !seen.contains(&p.name)).map(|p| p.name.as_str()).collect();
    if !missing.is_empty() {
        errors.push((class.line, format!("{} also has {}", class.name, missing.join(", "))));
    }
    errors
}

/// The class's struct; `class` and `layout` agree (check)
fn render(class: &Class, layout: &Layout) -> String {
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
        let (_, returned, _) = cpp_type(&v.ty, space);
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
        "\n    /// The object that has what this one does not set: null for none\n    const {name}* GetParent() const {{ return agl::utl::GetParentObject(this, {{&s_pType, engine::pParamTypeVtable}}); }}\n\n    /// The game's type object of the class\n    __attribute__((weak)) static const void* s_pType;\n\nprivate:\n"
    );
    // (the members in the order of their offsets, what no value covers between them; the asserts say where each is)
    let mut members: Vec<(u32, u32, String, String)> = Vec::new();
    for v in &class.values {
        let p = layout.values.iter().find(|p| p.name == v.name).unwrap();
        let (cpp, _, size) = cpp_type(&v.ty, space);
        members.push((p.offset, size, cpp, format!("m_{}", v.name)));
        members.push((p.own, 1, "u8".into(), format!("m_Own{}", v.name)));
    }
    members.sort();
    let mut at = HEADER_SIZE;
    for (offset, size, cpp, member) in &members {
        if *offset > at {
            let _ = writeln!(o, "    u8 m_Reserved{at:03x}[{:#x}]{{}};", offset - at);
        }
        let _ = writeln!(o, "    {cpp} {member}{{}};");
        at = offset + size;
    }
    let _ = write!(o, "\n    struct Layout;\n}};\nstatic_assert(sizeof({name}) == {:#x});\nstruct {name}::Layout {{\n", layout.size);
    for (offset, _, _, member) in &members {
        let _ = writeln!(o, "    static_assert(NN_OFFSETOF({name}, {member}) == {offset:#x});");
    }
    let _ = write!(o, "}};\n\n}}  // namespace {space}\n");
    o
}

/// The header of a description: its text, or the errors, each `<file>:<line>: <what>`
fn generate(path: &str, text: &str, layout_path: &str, layout: &str, image_names: &str) -> Result<String, Vec<String>> {
    let at = |path: &str, (line, what): (Line, String)| format!("{path}:{line}: {what}");
    let layouts = parse_layout(layout).map_err(|e| vec![at(layout_path, e)])?;
    let classes = parse(text).map_err(|e| vec![at(path, e)])?;
    let mut o = format!(
        "// Made from libs/settings/{} by ounce tool settings: change that file, not this one.\n#pragma once\n\n#include \"agl/agl_Parameter.h\"\n#include \"engine/engine_Calls.h\"\n#include \"nn/util/util_MathTypes.h\"\n",
        Path::new(path).file_name().unwrap_or_default().to_string_lossy()
    );
    let mut errors = Vec::new();
    for class in &classes {
        let layout = layouts.iter().find(|l| l.name == class.name);
        let wrong = check(class, layout, image_names);
        if wrong.is_empty() {
            o.push('\n');
            o += &render(class, layout.unwrap());
        }
        errors.extend(wrong.into_iter().map(|e| at(path, e)));
    }
    if errors.is_empty() { Ok(o) } else { Err(errors) }
}

pub fn command(args: &[String]) -> Result<(), String> {
    let [input, a, layout, b, image_names, c, out] = args else { return Err(USAGE.into()) };
    if (a.as_str(), b.as_str(), c.as_str()) != ("--layout", "--image-names", "--out") {
        return Err(USAGE.into());
    }
    let read = |p: &String| std::fs::read_to_string(p).map_err(|e| format!("{p}: {e}"));
    let header = generate(input, &read(input)?, layout, &read(layout)?, &read(image_names)?).map_err(|e| e.join("\n"))?;
    // (left alone when it is the same: what includes it does not compile again)
    if std::fs::read_to_string(out).ok().as_deref() != Some(header.as_str()) {
        std::fs::write(out, header).map_err(|e| format!("{out}: {e}"))?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    const LAYOUT: &str = "# head\na::Fog\t0x40\t0x84e5da18\n\tKind\tenum\t0x30\t0x34\n\tDensity\tf32\t0x28\t0x35\n\tNext\ta::Fog\t0x38\t0x36\n";
    const NAMES: &str = "IMAGE_ALIAS(0x84e5da18, a::Fog::s_pType);";

    fn errors(text: &str) -> Vec<String> {
        generate("Fog.settings", text, "layout.tsv", LAYOUT, NAMES).unwrap_err()
    }

    #[test]
    fn a_class_has_the_tables_layout() {
        let h = generate("x/Fog.settings", "/// A fog\nclass a::Fog {\n  Kind enum // which\n  Density f32\n  Next Fog\n}\n", "", LAYOUT, NAMES).unwrap();
        for s in [
            "/// A fog\nstruct Fog : agl::utl::ParameterObjHeader {",
            "    /// which\n    const s32& Kind() const {\n        const Fog* pParent = m_OwnKind & 1 ? nullptr : GetParent();\n        return pParent ? pParent->Kind() : m_Kind;\n",
            "const a::Fog* Next() const {",
            "    f32 m_Density{};\n    u8 m_Reserved02c[0x4]{};\n    s32 m_Kind{};\n    u8 m_OwnKind{};\n    u8 m_OwnDensity{};\n    u8 m_OwnNext{};\n    u8 m_Reserved037[0x1]{};\n    const a::Fog* m_Next{};\n",
            "static_assert(sizeof(Fog) == 0x40);",
            "static_assert(NN_OFFSETOF(Fog, m_OwnDensity) == 0x35);",
        ] {
            assert!(h.contains(s), "{s}\nis not in\n{h}");
        }
    }

    #[test]
    fn what_the_game_does_not_have_is_an_error_at_its_line() {
        assert_eq!(
            errors("class a::Fog {\n  Kind s32\n  Densty f32\n  Next Fog\n  Next Fog\n}\n"),
            [
                "Fog.settings:2: Kind is enum in the game, not s32",
                "Fog.settings:3: a::Fog has no value Densty",
                "Fog.settings:5: Next is here twice",
                "Fog.settings:1: a::Fog also has Density",
            ]
        );
        assert_eq!(errors("\nclass a::Fox {\n}\n"), ["Fog.settings:2: the layout table has no a::Fox: re --game oot settings table"]);
        assert_eq!(errors("class a::Fog {\n  Kind an enum\n}\n"), ["Fog.settings:2: `Kind an enum` is not `<name> <type>`, nor the class's `}`"]);
        assert_eq!(errors("class a::Fog {\n"), ["Fog.settings:1: the class has no `}`"]);
        let e = generate("Fog.settings", "class a::Fog {\n  Kind enum\n  Density f32\n  Next Fog\n}\n", "", LAYOUT, "").unwrap_err();
        assert_eq!(e, ["Fog.settings:1: games/oot/patches/image_symbols.h has no IMAGE_ALIAS(0x84e5da18, a::Fog::s_pType);"]);
    }
}
