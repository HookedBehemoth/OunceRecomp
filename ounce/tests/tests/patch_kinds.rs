//! The patch declarations of runtime/patch.h as C and as C++ (fixtures/patch_kinds.c, every kind of them): the compiler's
//! records are the scan's in both, and the functions the lifted code calls have their names and do the same.

use ounce_tests::*;
use std::process::Command;

fn check(name: &str, compiler: &str, flags: &[&str]) {
    let t = Tmp::new(name);
    let rt = t.join("rt64");
    rt64(&rt);
    let src = t.join(name);
    let mut text = fixture("patch_kinds.c");
    if name.ends_with(".cpp") {
        // (as libs' files are written: the declarations in a namespace, a digit separator before them)
        let (from, to) = (find(&text, "PATCH_AT("), find(&text, "/* ---- what the lift and the runtime define"));
        text = format!("{}[[maybe_unused]] constexpr int kMany = 1'000;\nnamespace host::patches {{\n{}}}  // namespace\nusing namespace host::patches;\n{}", &text[..from], &text[from..to], &text[to..]);
    }
    std::fs::write(&src, text).unwrap();
    let mut args: Vec<String> = flags.iter().map(|s| s.to_string()).collect();
    args.extend(["-O1", "-D_GNU_SOURCE", "-mcx16", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"].map(String::from));
    args.extend(["runtime", "libs/include/host", "libs/include", "libs/include/vk"].map(inc));
    args.extend([format!("-I{}", rt.display()), src.display().to_string()]);
    let object = t.join("fixture.o");
    run(Command::new(compiler).args(&args).arg("-c").arg("-o").arg(&object));
    // (each declaration's record, as the build compares them)
    let line = ounce_lift::patch::check_records(&t.join(""), std::slice::from_ref(&src), std::slice::from_ref(&object)).unwrap();
    assert!(line.starts_with("patch declarations: 23, "), "{line}");
    let exe = t.join("fixture");
    run(Command::new(compiler).arg(&object).arg("-o").arg(&exe));
    assert_eq!(text_of(&exe), "ok\n");
}

fn text_of(exe: &std::path::Path) -> String {
    text(&run(&mut Command::new(exe)).stdout)
}

#[test]
fn in_c() {
    check("kinds.c", &cc(), &["-std=gnu17"]);
}

#[test]
fn in_cpp() {
    check("kinds.cpp", &cxx(), &["-std=c++20", "-fno-exceptions", "-fno-rtti"]);
}

/// A PATCH_AT_SITE whose operands are not its function's parameters is a compile error in both languages.
#[test]
fn another_sites_operands_are_checked() {
    let t = Tmp::new("site-operands");
    let rt = t.join("rt64");
    rt64(&rt);
    let decl = "#include \"hos.h\"\nPATCH_AT(0x80001000, word(0x1), after, none, f, x0) { (void)x0; }\nPATCH_AT_SITE(0x80001010, word(0x1), after, none, f, OPERAND);\n";
    for (file, compiler, std) in [("a.c", cc(), "-std=gnu17"), ("a.cpp", cxx(), "-std=c++20")] {
        for (operand, ok) in [("x5", true), ("w5", false)] {
            let src = t.join(file);
            std::fs::write(&src, decl.replace("OPERAND", operand)).unwrap();
            let mut c = Command::new(&compiler);
            c.args([std, "-D_GNU_SOURCE", "-fsyntax-only"]).args(["runtime", "libs/include/host", "libs/include", "libs/include/vk"].map(inc)).arg(format!("-I{}", rt.display())).arg(&src);
            let o = output(&mut c);
            assert_eq!(o.status.success(), ok, "{file} {operand}: {}", text(&o.stderr));
            assert!(ok || text(&o.stderr).contains("its operands differ from"), "{}", text(&o.stderr));
        }
    }
}
