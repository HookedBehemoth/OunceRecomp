// re dec's Ghidra side (tools/re/recmd.py cmd_dec): decompiles the functions at the given addresses of the analyzed
// project's program to <outdir>/<addr>.c, with a report <outdir>/<addr>.txt that recmd prints above the C. Read only:
// every change below is in memory, nothing is saved.
//
// No pointer arithmetic: C scales an offset from a typed pointer by its element size (int *p; p[0x120] is byte 0x480),
// which reads as a byte offset by mistake. So every parameter, and every local the decompiler typed as a pointer, is
// retyped as a 64-bit integer and the function decompiled again (up to 4 rounds), until no variable is a pointer: then
// every offset in the C is a byte offset. Any pointer-typed variable left is named in the report (POINTER lines).
//
// Extents: the lifter's (<outdir>/<addr>.body, written by recmd), not Ghidra's guess, which ran into neighbours and
// tail-call targets. Every branch leaving the extent is overridden to CALL_RETURN and its target made a function.
//
// The report's lines: ERROR (no C: why), WARN (the decompiler's own error / warning text, an unfinished decompile, a
// function created here), POINTER (a variable still typed as a pointer), ROUNDS n. Args: <outdir> <addr>...
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.ClangLine;
import ghidra.app.decompiler.ClangToken;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.decompiler.PrettyPrinter;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressRange;
import ghidra.program.model.address.AddressSet;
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

    private List<Function> overlapping(AddressRange rg) {
        List<Function> l = new ArrayList<>();
        Iterator<Function> it = currentProgram.getFunctionManager().getFunctionsOverlapping(new AddressSet(rg));
        while (it.hasNext()) {
            l.add(it.next());
        }
        return l;
    }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (int i = 1; i < a.length; i++) {
            List<String> rep = new ArrayList<>();
            String text = "";
            // (the function's extent is the lifter's (<outdir>/<addr>.body: "start end" runs, end exclusive), not
            // Ghidra's: its own analysis misses functions and guesses extents that run into neighbours)
            AddressSet body = new AddressSet();
            java.io.File bf = new java.io.File(a[0] + "/" + a[i] + ".body");
            if (bf.exists()) {
                for (String l : java.nio.file.Files.readAllLines(bf.toPath())) {
                    String[] se = l.trim().split(" ");
                    if (se.length == 2) {
                        body.add(toAddr(se[0]), toAddr(se[1]).subtract(1));
                    }
                }
            }
            Address entry = toAddr(a[i]);
            Function f = getFunctionAt(entry);
            if (!body.isEmpty()) {
                for (AddressRange rg : body) {
                    disassemble(rg.getMinAddress());
                }
                if (f != null && !f.getBody().equals(body)) {
                    try {
                        f.setBody(body);
                    } catch (Exception e) {
                        // (a neighbour Ghidra made overlaps the lifter's extent: remove those, in memory)
                        for (AddressRange rg : body) {
                            for (Function o : overlapping(rg)) {
                                if (!o.getEntryPoint().equals(entry)) {
                                    removeFunction(o);
                                }
                            }
                        }
                        try {
                            f.setBody(body);
                        } catch (Exception e2) {
                            rep.add("WARN the extent is Ghidra's, not the lifter's: " + e2.getMessage());
                        }
                    }
                } else if (f == null) {
                    for (AddressRange rg : body) {
                        for (Function o : overlapping(rg)) {
                            removeFunction(o);
                        }
                    }
                    CreateFunctionCmd c = new CreateFunctionCmd(null, entry, body, SourceType.USER_DEFINED);
                    if (c.applyTo(currentProgram)) {
                        f = getFunctionAt(entry);
                    }
                }
            }
            if (f != null && !body.isEmpty()) {
                // (a branch out of the lifter's extent is a tail call: give its target a function, in memory, or the
                // decompiler reads the target's code as more of this one)
                for (Address pc : body.getAddresses(true)) {
                    ghidra.program.model.listing.Instruction ins = getInstructionAt(pc);
                    if (ins == null) {
                        continue;
                    }
                    for (Address t : ins.getFlows()) {
                        if (!body.contains(t) && ins.getFlowType().isJump()) {
                            ins.setFlowOverride(ghidra.program.model.listing.FlowOverride.CALL_RETURN);
                        }
                        if (!body.contains(t) && getFunctionAt(t) == null) {
                            Function o = getFunctionContaining(t);
                            if (o != null && !o.getEntryPoint().equals(entry)) {
                                removeFunction(o);
                            }
                            disassemble(t);
                            if (createFunction(t, null) == null) {
                                rep.add("WARN no function could be made at the tail-call target " + t);
                            }
                        }
                    }
                }
            }
            if (f == null) {
                disassemble(entry);
                f = createFunction(entry, null);
                if (f != null) {
                    rep.add("WARN no lifter extent: the function and its extent are Ghidra's guess");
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
