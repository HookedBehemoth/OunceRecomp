"""Game-free: hrhost/weak_check.py --undefined on a small archive and executable linked as the game's is (lld,
--gc-sections): a weak reference that the link keeps and nothing defines fails, listed or not; one in dropped code fails
unless the list holds it; a listed name that the link defines fails; a defined one passes.

python -I -B ounce/tests/py/weak_check.py [--cxx clang++]
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

# libs' stand-in: a weak body the link keeps (listed in allowed.txt, as the first check wants one), and weak references
LIB = """
namespace ns {
__attribute__((weak)) extern int* const s_live;
__attribute__((weak)) extern int* const s_dead;
__attribute__((weak)) extern int* const s_defined;
__attribute__((weak)) int Body() { return 1; }
}
int Live() { return *ns::s_live + *ns::s_defined + ns::Body(); }
int Dead() { return *ns::s_dead; }
"""
MAIN = """
namespace ns { extern int* const s_defined; int g; int* const s_defined = &g; }
int Live();
int main() { return Live(); }
"""


def check(cond, what):
    if not cond:
        raise SystemExit("FAIL: " + what)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxx", default="clang++")
    a = p.parse_args()
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        (d / "lib.cpp").write_text(LIB)
        (d / "main.cpp").write_text(MAIN)
        for n in ("lib", "main"):
            subprocess.run([a.cxx, "-O1", "-ffunction-sections", "-fdata-sections", "-c", str(d / f"{n}.cpp"), "-o",
                            str(d / f"{n}.o")], check=True)
        ar = shutil.which("llvm-ar") or "ar"
        subprocess.run([ar, "rcs", str(d / "libx.a"), str(d / "lib.o")], check=True)
        subprocess.run([a.cxx, "-fuse-ld=lld", "-Wl,--gc-sections", f"-Wl,-Map={d / 'x.map'}", str(d / "main.o"),
                        str(d / "libx.a"), "-o", str(d / "x")], check=True)
        (d / "weak_allowed.txt").write_text("_ZN2ns4BodyEv\n")

        def run(*listed):
            (d / "undefined.txt").write_text("".join(f"{n}  # test\n" for n in listed))
            r = subprocess.run([sys.executable, "-I", "-B", str(ROOT / "hrhost/weak_check.py"), str(d / "libx.a"),
                                str(d / "x.map"), str(d / "weak_allowed.txt"), "--name", "x", "--undefined", str(d / "x"),
                                str(d / "undefined.txt")], capture_output=True, text=True)
            return r.returncode, r.stdout + r.stderr

        live, dead, defined = "_ZN2ns6s_liveE", "_ZN2ns6s_deadE", "_ZN2ns9s_definedE"
        code, out = run()
        check(code != 0 and "0 at run time): ns::s_live" in out, f"a kept weak reference to nothing passed:\n{out}")
        check("nothing in the link defines: ns::s_dead" in out, f"a dropped weak reference to nothing, unlisted, passed:\n{out}")
        check("s_defined" not in out, f"a weak reference the link defines failed:\n{out}")
        code, out = run(live, dead)
        check(code != 0 and "0 at run time): ns::s_live" in out, f"listing a kept weak reference made it pass:\n{out}")
        check("ns::s_dead" not in out, f"a listed dropped weak reference failed:\n{out}")
        code, out = run(dead, defined)
        check("defined in the link or no longer referred to: ns::s_defined" in out, f"a listed defined name passed:\n{out}")
    print("weak_check: ok")


main()
