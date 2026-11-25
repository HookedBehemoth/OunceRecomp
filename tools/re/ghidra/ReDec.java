// re dec's Ghidra side (tools/re/recmd.py cmd_dec): decompiles the functions at the given addresses of the analyzed
// project's program to <outdir>/<addr>.c, with a report <outdir>/<addr>.txt that recmd prints above the C. Read only:
// every change below is in memory, nothing is saved.
//
// No pointer arithmetic: C scales an offset from a typed pointer by its element size (int *p; p[0x120] is byte 0x480),
// which reads as a byte offset by mistake. So every parameter, and every local the decompiler typed as a pointer, is
// retyped as a 64-bit integer and the function decompiled again (up to 4 rounds), until no variable is a pointer: then
// every offset in the C is a byte offset. Any pointer-typed variable left is named in the report (POINTER lines).
//
// The report's lines: ERROR (no C: why), WARN (the decompiler's own error / warning text, an unfinished decompile, a
// function created here), POINTER (a variable still typed as a pointer), ROUNDS n. Args: <outdir> <addr>...
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.ClangLine;
import ghidra.app.decompiler.ClangToken;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.decompiler.PrettyPrinter;
import ghidra.program.model.address.Address;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.LongDataType;
import ghidra.program.model.data.Pointer;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Parameter;
import ghidra.program.model.pcode.HighFunction;
import ghidra.program.model.pcode.HighFunctionDBUtil;
import ghidra.program.model.pcode.HighSymbol;
import ghidra.program.model.symbol.SourceType;

import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.List;

public class ReDec extends GhidraScript {
    private static boolean isPointer(DataType t) {
        return t instanceof Pointer;
    }

    private int renamed = 1000;

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (int i = 1; i < a.length; i++) {
            List<String> rep = new ArrayList<>();
            String text = "";
            Function f = getFunctionAt(toAddr(a[i]));
            if (f == null) {
                disassemble(toAddr(a[i]));
                f = createFunction(toAddr(a[i]), null);
                if (f != null) {
                    rep.add("WARN the analysis had no function here: created now (its extent is Ghidra's guess)");
                }
            }
            if (f == null) {
                rep.add("ERROR Ghidra could not make a function at " + a[i]);
            } else {
                int tx = currentProgram.startTransaction("re dec");
                try {
                    for (Parameter p : f.getParameters()) {
                        p.setDataType(LongDataType.dataType, SourceType.USER_DEFINED);
                    }
                    DecompileResults r = null;
                    int round = 0;
                    List<String> left = new ArrayList<>();
                    while (true) {
                        round++;
                        r = d.decompileFunction(f, 600, monitor);
                        HighFunction h = r.getHighFunction();
                        left.clear();
                        if (h == null) {
                            break;
                        }
                        List<HighSymbol> ptrs = new ArrayList<>();
                        Iterator<HighSymbol> it = h.getLocalSymbolMap().getSymbols();
                        while (it.hasNext()) {
                            HighSymbol s = it.next();
                            if (isPointer(s.getDataType())) {
                                ptrs.add(s);
                                left.add(s.getName() + " : " + ((Pointer) s.getDataType()).getDataType().getName() + " "
                                         + ((Pointer) s.getDataType()).getDataType().getLength());
                            }
                        }
                        if (ptrs.isEmpty() || round >= 4) {
                            break;
                        }
                        for (HighSymbol s : ptrs) {
                            try {
                                // (renamed as a long too, so its name does not say pointer: plVar22 -> rVarN, r for retyped,
                                // N unique: Ghidra renumbers its names every round)
                                String n = s.getName().matches("^p+[a-z]*Var\\d+$") ? "rVar" + (++renamed) : s.getName();
                                HighFunctionDBUtil.updateDBVariable(s, n.equals(s.getName()) ? null : n,
                                                                    LongDataType.dataType, SourceType.USER_DEFINED);
                            } catch (Exception e) {
                                rep.add("WARN could not retype " + s.getName() + ": " + e.getMessage());
                            }
                        }
                    }
                    rep.add("ROUNDS " + round);
                    for (String s : left) {
                        rep.add("POINTER " + s);
                    }
                    String err = r == null ? "no result" : r.getErrorMessage();
                    if (r == null || r.getDecompiledFunction() == null) {
                        rep.add("ERROR no C: " + (err == null || err.isEmpty() ? "(no message)" : err.trim()));
                    } else {
                        // (each line with the lowest instruction address its tokens come from, "  @80583f54", so a
                        // claim can be cited and checked in fn / asm)
                        StringBuilder b = new StringBuilder();
                        for (ClangLine ln : new PrettyPrinter(f, r.getCCodeMarkup(), null).getLines()) {
                            StringBuilder t = new StringBuilder(ln.getIndentString());
                            Address lo = null;
                            for (ClangToken k : ln.getAllTokens()) {
                                t.append(k.getText());
                                Address m = k.getMinAddress();
                                if (m != null && (lo == null || m.compareTo(lo) < 0)) {
                                    lo = m;
                                }
                            }
                            b.append(t);
                            if (lo != null) {
                                b.append("  @").append(lo.toString());
                            }
                            b.append("\n");
                        }
                        text = b.toString();
                        if (!r.decompileCompleted()) {
                            rep.add("WARN the decompile did not complete");
                        }
                        if (err != null && !err.trim().isEmpty()) {
                            for (String l : err.trim().split("\n")) {
                                rep.add("WARN decompiler: " + l.trim());
                            }
                        }
                    }
                } finally {
                    currentProgram.endTransaction(tx, false);
                }
            }
            try (PrintWriter w = new PrintWriter(a[0] + "/" + a[i] + ".c")) {
                w.print(text);
            }
            try (PrintWriter w = new PrintWriter(a[0] + "/" + a[i] + ".txt")) {
                for (String l : rep) {
                    w.println(l);
                }
            }
        }
    }
}
