# a64-kit (vendored subset)

Copied unmodified from NotRexed's a64-kit (Rexcomp's AArch64 kit, `Porting Tools\Rexcomp\a64-kit`, a link to
`Ports\TOTK\TOTKPort\a64-kit`) at TOTKPort commit `60de030` (2026-10-30). Only the parts the lifter pipeline needs:
`lift/` (lifter, suyu's translator and its ctypes binding), `rt/` (guest model), `tools/nso.py`, `tools/toolchain.py`,
`tools/survey.py`, `hos/nx_image.py`, `tests/insn_test.py`.

Removed since: `lift/` and `tests/insn_test.py` (OunceRecomp's own lifter, `ounce/lift`, replaced them, docs/lifter.md).

Changed since: `rt/a64.h` and `rt/a64_rt.c` are OunceRecomp's own now (marked `(fork)`): the 64-bit guest window, setjmp
through the host (`hos_sj_call`), the guest FP mode, and since the removal of the guest-address path (2026-11) no
function lookup: code pointers are host function pointers, `a64_fn_of` / `a64_call_received` / `a64_icall` take only
those, `a64_guest_of` reads the lift's code-pointer table (docs/lifter-output.md, "Indirect calls and jumps"). A
refresh from upstream would undo these.

It is vendored, not referenced in place, so that building `a64emit.dll` and `lld-link.exe` (both written next to
their sources) never writes into the TOTKPort checkout, and so that this project is pinned to one version.
mkw-recomp's changes live outside this folder (`nx2/`): they wrap these modules instead of editing them, so the
copy can be refreshed from upstream by copying the files again.

Licensing: the kit was GPL through suyu's translator (`lift/suyu/arm64_to_c.h`, removed); OunceRecomp is GPL-3.0-or-later.
See `NOTICE.TOTKPort.md`.
