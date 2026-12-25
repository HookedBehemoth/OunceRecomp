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
// libs' types ("-types <gdt>", retypes.py's archive): the function's and its callees' libs signatures, the image
// aliases' types and names; a pointer to one of libs' structs keeps its type (accessed past its end: a copy of the struct
// grown to cover it), every other pointer is a long as above. Each field keeps its byte offset beside it (/*+0x18*/),
// an index or added count on a typed pointer its element size (/*x0x98*/).
//
// The report's lines: ERROR (no C: why), WARN (the decompiler's own error / warning text, an unfinished decompile, a
// function created here), POINTER (a variable still typed as a pointer), ROUNDS n; typed: TYPED <Sig_ index> <prototype>,
// CALLEES n, GROWN <var> <libs type> <libs size> <grown size>, INDEXED <var> <type> <size>, VAR <var> <type>, ALIAS
// <address> <name> <type>, SIGS. Args: <outdir> [-types <gdt>] <addr>...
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

import ghidra.app.cmd.function.ApplyFunctionSignatureCmd;
import ghidra.app.cmd.function.FunctionRenameOption;
import ghidra.app.decompiler.ClangFieldToken;
import ghidra.program.model.data.Composite;
import ghidra.program.model.data.DataTypeConflictHandler;
import ghidra.program.model.data.FileDataTypeManager;
import ghidra.program.model.data.FunctionDefinition;
import ghidra.program.model.data.TypeDef;
import ghidra.program.model.data.Structure;
import ghidra.program.model.pcode.PcodeOp;
import ghidra.program.model.pcode.PcodeOpAST;
import ghidra.program.model.pcode.HighVariable;
import ghidra.program.model.symbol.Namespace;
import ghidra.app.util.NamespaceUtils;

import java.io.PrintWriter;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.List;

public class ReDec extends GhidraScript {
    private static boolean isPointer(DataType t) {
        return t instanceof Pointer;
    }

    // ---- libs' types (retypes.py's archive, "-types <gdt>"): absent, every variable is a long as before

    private Map<Long, List<FunctionDefinition>> sigs = new HashMap<>();
    private Set<Long> sigApplied = new HashSet<>();
    private Map<String, String> grownFrom = new HashMap<>();
    private Map<String, String> grown = new HashMap<>();

    private static DataType base(DataType t) {
        while (t instanceof TypeDef) {
            t = ((TypeDef) t).getBaseDataType();
        }
        return t;
    }

    // (a pointer to one of libs' structs, unions or vtables: kept; any other pointer is retyped as a long)
    private static boolean libsPointer(DataType t) {
        if (!(t instanceof Pointer)) {
            return false;
        }
        DataType p = base(((Pointer) t).getDataType());
        return p instanceof Composite && p.getLength() > 1 && p.getCategoryPath().getPath().matches("^/(DWARF|retypes_grown)\\b.*");
    }

    private void loadTypes(String gdt, List<String> glob) throws Exception {
        FileDataTypeManager arch = FileDataTypeManager.openFileArchive(new java.io.File(gdt), false);
        ghidra.program.model.data.Category cat = arch.getCategory(new ghidra.program.model.data.CategoryPath("/DWARF/_UNCATEGORIZED_/retypes"));
        Iterator<DataType> it = cat == null ? arch.getAllDataTypes() : java.util.Arrays.asList(cat.getDataTypes()).iterator();
        List<String[]> aliases = new ArrayList<>();
        Map<String, DataType> aliasType = new HashMap<>();
        while (it.hasNext()) {
            DataType d = it.next();
            if (!d.getCategoryPath().getPath().endsWith("/retypes") || !(d instanceof TypeDef)) {
                continue;
            }
            String n = d.getName();
            java.util.regex.Matcher m = java.util.regex.Pattern.compile("^Sig_([0-9a-f]{8})_(\\d+)$").matcher(n);
            if (m.matches()) {
                DataType p = base(d);
                if (p instanceof Pointer && ((Pointer) p).getDataType() instanceof FunctionDefinition) {
                    long at = Long.parseLong(m.group(1), 16);
                    List<FunctionDefinition> l = sigs.computeIfAbsent(at, k -> new ArrayList<>());
                    int i = Integer.parseInt(m.group(2));
                    while (l.size() <= i) {
                        l.add(null);
                    }
                    l.set(i, (FunctionDefinition) ((Pointer) p).getDataType());
                }
                continue;
            }
            m = java.util.regex.Pattern.compile("^ImageAlias_([0-9a-f]{8})_(\\w+)$").matcher(n);
            if (m.matches()) {
                aliases.add(new String[] {m.group(1), m.group(2)});
                aliasType.put(n, ((TypeDef) d).getBaseDataType());
            }
        }
        // (an image alias: its libs type and name at its address)
        Set<String> done = new HashSet<>();
        for (String[] al : aliases) {
            DataType t = aliasType.get("ImageAlias_" + al[0] + "_" + al[1]);
            if (t == null || t.getLength() <= 0) {
                continue;
            }
            // (the game's main and the SDK are programs of their own: the other one's variables are not in this one)
            if (!currentProgram.getMemory().contains(toAddr(al[0]))) {
                continue;
            }
            glob.add("ALIAS " + al[0] + " " + al[1] + " " + t.getDisplayName());
            if (!done.add(al[0])) {
                continue;
            }
            try {
                Address at = toAddr(al[0]);
                DataType r = currentProgram.getDataTypeManager().resolve(t, DataTypeConflictHandler.DEFAULT_HANDLER);
                currentProgram.getListing().clearCodeUnits(at, at.add(r.getLength() - 1), false);
                currentProgram.getListing().createData(at, r);
                currentProgram.getSymbolTable().createLabel(at, al[1], SourceType.USER_DEFINED).setPrimary();
            } catch (Exception e) {
                glob.add("WARN the image alias " + al[1] + " could not be typed: " + e.getMessage());
            }
        }
    }

    // (a type as libs names it: gsys::ModelUnit*)
    static String qn(DataType t) {
        if (t == null) {
            return "void";
        }
        if (t instanceof Pointer) {
            return qn(((Pointer) t).getDataType()) + "*";
        }
        String p = t.getCategoryPath().getPath().replaceFirst("^/retypes_grown/\\d+", "");
        if (!p.startsWith("/DWARF")) {
            return t.getDisplayName();
        }
        p = p.replaceFirst("^/DWARF(/_UNCATEGORIZED_)?", "");
        return (p.isEmpty() ? "" : p.substring(1).replace("/", "::") + "::") + t.getName();
    }

    static String proto(FunctionDefinition fd) {
        StringBuilder b = new StringBuilder(qn(fd.getReturnType()) + " (");
        ghidra.program.model.data.ParameterDefinition[] ps = fd.getArguments();
        for (int i = 0; i < ps.length; i++) {
            b.append(i > 0 ? ", " : "").append("a" + i + " ").append(qn(ps[i].getDataType()));
        }
        return b.append(")").toString();
    }

    // (the function's libs signature, when retypes.py found one: "<n> <prototype>", n its Sig_ index; or null)
    private String applySig(Function f, List<String> rep) {
        List<FunctionDefinition> l = sigs.get(f.getEntryPoint().getOffset());
        if (l == null) {
            return null;
        }
        FunctionDefinition fd = null;
        int which = -1;
        Set<String> protos = new java.util.LinkedHashSet<>();
        for (int i = 0; i < l.size(); i++) {
            FunctionDefinition x = l.get(i);
            if (x != null) {
                if (fd == null) {
                    fd = x;
                    which = i;
                }
                protos.add(proto(x));
            }
        }
        if (fd == null) {
            return null;
        }
        if (rep != null && protos.size() > 1) {
            rep.add("SIGS libs gives this function " + protos.size() + " signatures: " + String.join(" | ", protos)
                    + "; the first is applied");
        }
        if (sigApplied.add(f.getEntryPoint().getOffset())) {
            FunctionDefinition r = (FunctionDefinition) currentProgram.getDataTypeManager().resolve(fd,
                DataTypeConflictHandler.DEFAULT_HANDLER).copy(currentProgram.getDataTypeManager());
            try {
                r.setCallingConvention(currentProgram.getCompilerSpec().getDefaultCallingConvention().getName());
            } catch (Exception e) {
                // (left as it is)
            }
            ApplyFunctionSignatureCmd c = new ApplyFunctionSignatureCmd(f.getEntryPoint(), r,
                SourceType.USER_DEFINED, true, FunctionRenameOption.NO_CHANGE);
            if (!c.applyTo(currentProgram, monitor)) {
                if (rep != null) {
                    rep.add("WARN libs' signature could not be applied: " + c.getStatusMsg());
                }
                return null;
            }
        }
        StringBuilder b = new StringBuilder(which + " " + qn(f.getReturnType()) + " (");
        Parameter[] ps = f.getParameters();
        for (int i = 0; i < ps.length; i++) {
            b.append(i > 0 ? ", " : "").append("a" + i + " ").append(qn(ps[i].getDataType()));
            if (ps[i].getRegister() != null) {
                b.append(" ").append(ps[i].getRegister().getName().toLowerCase());
            }
        }
        return b.append(")").toString();
    }

    // (the bytes one step of an index or an added constant moves on an expression of this type: a pointer's target's
    // size, an array's element's; 0 when it is no typed pointer or array)
    static int scale(DataType t) {
        t = base(t);
        if (t instanceof Pointer) {
            DataType p = ((Pointer) t).getDataType();
            p = p == null ? null : base(p);
            return p == null || p instanceof ghidra.program.model.data.FunctionDefinition ? 0 : Math.max(p.getLength(), 0);
        }
        if (t instanceof ghidra.program.model.data.Array) {
            return ((ghidra.program.model.data.Array) t).getElementLength();
        }
        return 0;
    }

    static DataType fieldType(ClangFieldToken k) {
        DataType s = base(k.getDataType());
        if (s instanceof Pointer) {
            s = base(((Pointer) s).getDataType());
        }
        if (!(s instanceof Composite)) {
            return null;
        }
        for (ghidra.program.model.data.DataTypeComponent c : ((Composite) s).getDefinedComponents()) {
            if (c.getOffset() == k.getOffset() && k.getText().equals(c.getFieldName())) {
                return c.getDataType();
            }
        }
        if (s instanceof Structure) {
            ghidra.program.model.data.DataTypeComponent c = ((Structure) s).getComponentAt(k.getOffset());
            return c == null ? null : c.getDataType();
        }
        return null;
    }

    static int nextTok(List<ClangToken> l, int i) {
        for (i++; i < l.size(); i++) {
            if (!l.get(i).getText().isBlank()) {
                return i;
            }
        }
        return -1;
    }

    static Long constOf(ClangToken k) {
        if (k instanceof ghidra.app.decompiler.ClangVariableToken && k.getVarnode() != null && k.getVarnode().isConstant()) {
            return k.getVarnode().getOffset();
        }
        try {
            return Long.decode(k.getText());
        } catch (NumberFormatException e) {
            return null;
        }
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
        int first = 1;
        List<String> glob = new ArrayList<>();
        if (a.length > 2 && a[1].equals("-types")) {
            int ttx = currentProgram.startTransaction("re dec types");
            loadTypes(a[2], glob);
            currentProgram.endTransaction(ttx, true);
            first = 3;
        }
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (int i = first; i < a.length; i++) {
            List<String> rep = new ArrayList<>(glob);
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
                    String proto = sigs.isEmpty() ? null : applySig(f, rep);
                    if (proto != null) {
                        rep.add("TYPED " + proto);
                    } else {
                        for (Parameter p : f.getParameters()) {
                            p.setDataType(LongDataType.dataType, SourceType.USER_DEFINED);
                        }
                    }
                    // (the callees libs knows, typed too: their arguments and results type the caller's variables)
                    int typedCallees = 0;
                    for (Function c : f.getCalledFunctions(monitor)) {
                        if (applySig(c, null) != null) {
                            typedCallees++;
                        }
                    }
                    if (typedCallees > 0) {
                        rep.add("CALLEES " + typedCallees);
                    }
                    Set<String> fallback = new HashSet<>();
                    DecompileResults r = null;
                    int round = 0;
                    List<String> left = new ArrayList<>();
                    while (true) {
                        round++;
                        fallback.clear();
                        r = d.decompileFunction(f, 600, monitor);
                        HighFunction h = r.getHighFunction();
                        left.clear();
                        if (h == null) {
                            break;
                        }
                        List<HighSymbol> ptrs = new ArrayList<>();
                        Iterator<HighSymbol> it = h.getLocalSymbolMap().getSymbols();
                        // (a libs pointer indexed as an array (PTRADD) by a variable: an array of libs' struct; kept,
                        // its index printed with its element size)
                        // A constant index past the first element is an access past libs' struct (the object is
                        // larger than libs knows, or of a derived class): the variable gets a copy of the struct grown
                        // to cover it, so what libs names keeps its name and the rest reads as field_0x.. gaps
                        Set<String> indexed = new HashSet<>();
                        Map<String, Integer> grow = new HashMap<>();
                        Iterator<PcodeOpAST> ops = h.getPcodeOps();
                        while (ops.hasNext()) {
                            PcodeOpAST op = ops.next();
                            if (op.getOpcode() == PcodeOp.PTRADD) {
                                HighVariable hv = op.getInput(0).getHigh();
                                if (hv != null && hv.getSymbol() != null && libsPointer(hv.getDataType())) {
                                    String nm = hv.getSymbol().getName();
                                    if (op.getInput(1).isConstant() && op.getInput(2).isConstant()) {
                                        long need = (op.getInput(1).getOffset() + 1) * op.getInput(2).getOffset();
                                        if (need > 0 && need < 0x100000) {
                                            grow.merge(nm, (int) need, Math::max);
                                            continue;
                                        }
                                    }
                                    indexed.add(nm);
                                }
                            }
                        }
                        boolean grew = false;
                        Iterator<HighSymbol> gi = h.getLocalSymbolMap().getSymbols();
                        while (gi.hasNext()) {
                            HighSymbol s = gi.next();
                            Integer need = grow.get(s.getName());
                            if (need == null || indexed.contains(s.getName())) {
                                continue;
                            }
                            DataType pt = base(((Pointer) s.getDataType()).getDataType());
                            if (!(pt instanceof Structure) || need <= pt.getLength()) {
                                continue;
                            }
                            try {
                                String orig = grownFrom.getOrDefault(pt.getName() + "@" + pt.getCategoryPath(), qn(pt) + " " + pt.getLength());
                                Structure c = (Structure) pt.copy(currentProgram.getDataTypeManager());
                                c.setCategoryPath(new ghidra.program.model.data.CategoryPath("/retypes_grown/" + (++renamed)
                                                                                              + pt.getCategoryPath().getPath().replaceFirst("^/retypes_grown/\\d+", "")));
                                c.growStructure(need - c.getLength());
                                DataType rc = currentProgram.getDataTypeManager().resolve(c, DataTypeConflictHandler.DEFAULT_HANDLER);
                                grownFrom.put(rc.getName() + "@" + rc.getCategoryPath(), orig);
                                HighFunctionDBUtil.updateDBVariable(s, null, new ghidra.program.model.data.PointerDataType(rc, 8),
                                                                    SourceType.USER_DEFINED);
                                grown.put(s.getName(), orig + " " + need);
                                grew = true;
                            } catch (Exception e) {
                                indexed.add(s.getName());
                            }
                        }
                        if (grew && round < 6) {
                            continue;
                        }
                        while (it.hasNext()) {
                            HighSymbol s = it.next();
                            if (libsPointer(s.getDataType())) {
                                if (indexed.contains(s.getName())) {
                                    DataType pt = ((Pointer) s.getDataType()).getDataType();
                                    fallback.add(s.getName() + " " + qn(pt) + " " + pt.getLength());
                                }
                                continue;
                            }
                            if (isPointer(s.getDataType())) {
                                ptrs.add(s);
                                left.add(s.getName() + " : " + ((Pointer) s.getDataType()).getDataType().getName() + " "
                                         + ((Pointer) s.getDataType()).getDataType().getLength());
                            }
                        }
                        if (ptrs.isEmpty() || round >= 6) {
                            break;
                        }
                        for (HighSymbol s : ptrs) {
                            try {
                                // (renamed as a long too, so its name does not say pointer: plVar22 -> rVarN, r for retyped,
                                // N unique: Ghidra renumbers its names every round)
                                String n = s.getName().matches("^p+_?[A-Za-z]*Var\\d+$") ? "rVar" + (++renamed) : s.getName();
                                HighFunctionDBUtil.updateDBVariable(s, n.equals(s.getName()) ? null : n,
                                                                    LongDataType.dataType, SourceType.USER_DEFINED);
                            } catch (Exception e) {
                                rep.add("WARN could not retype " + s.getName() + ": " + e.getMessage());
                            }
                        }
                    }
                    rep.add("ROUNDS " + round);
                    for (String s : fallback) {
                        rep.add("INDEXED " + s);
                    }
                    grown.clear();
                    // (the variables typed from libs: their types, since the compacted C drops the declarations)
                    if (r != null && r.getHighFunction() != null) {
                        Iterator<HighSymbol> vs = r.getHighFunction().getLocalSymbolMap().getSymbols();
                        while (vs.hasNext()) {
                            HighSymbol s = vs.next();
                            if (libsPointer(s.getDataType())) {
                                DataType pt = ((Pointer) s.getDataType()).getDataType();
                                String g0 = grownFrom.get(pt.getName() + "@" + pt.getCategoryPath());
                                if (g0 != null) {
                                    rep.add("GROWN " + s.getName() + " " + g0 + " " + pt.getLength());
                                }
                                if (!s.isParameter()) {
                                    rep.add("VAR " + s.getName() + " " + qn(s.getDataType()));
                                }
                            }
                        }
                    }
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
                            String prev = "";
                            int prevOff = -1;
                            List<ClangToken> toks = ln.getAllTokens();
                            for (ClangToken k : toks) {
                                Address m = k.getMinAddress();
                                if (m != null && (lo == null || m.compareTo(lo) < 0)) {
                                    lo = m;
                                }
                            }
                            for (int ti = 0; ti < toks.size(); ti++) {
                                ClangToken k = toks.get(ti);
                                t.append(k.getText());
                                DataType kt = null;
                                boolean inStruct = false;
                                if (k instanceof ClangFieldToken) {
                                    // (a field of libs' struct keeps its byte offset beside it, from the pointer the
                                    // access goes through: x->a.b's is a's offset plus b's, (x->a).b's too; a constant
                                    // index into an array field is counted in)
                                    int off = ((ClangFieldToken) k).getOffset();
                                    if (prev.equals(".") && prevOff >= 0) {
                                        off += prevOff;
                                    }
                                    kt = fieldType((ClangFieldToken) k);
                                    while (base(kt) instanceof ghidra.program.model.data.Array) {
                                        int a0 = nextTok(toks, ti), a1 = a0 < 0 ? -1 : nextTok(toks, a0), a2 = a1 < 0 ? -1 : nextTok(toks, a1);
                                        Long idx = a1 < 0 ? null : constOf(toks.get(a1));
                                        if (a2 < 0 || !toks.get(a0).getText().equals("[") || idx == null || !toks.get(a2).getText().equals("]")) {
                                            break;
                                        }
                                        ghidra.program.model.data.Array at = (ghidra.program.model.data.Array) base(kt);
                                        off += (int) (idx * at.getElementLength());
                                        for (int x = ti + 1; x <= a2; x++) {
                                            t.append(toks.get(x).getText());
                                        }
                                        ti = a2;
                                        kt = at.getDataType();
                                    }
                                    int nx = nextTok(toks, ti);
                                    int nx2 = nx < 0 ? -1 : nextTok(toks, nx);
                                    boolean member = nx > 0 && (toks.get(nx).getText().equals(".")
                                        || toks.get(nx).getText().equals(")") && nx2 > 0 && toks.get(nx2).getText().equals("."));
                                    if (!member) {
                                        // (a struct member's member: its offset is in the last one's)
                                        t.append(String.format("/*+%#x*/", off));
                                    }
                                    prevOff = off;
                                    prev = "field";
                                    inStruct = base(kt) instanceof ghidra.program.model.data.Array;
                                } else if (!k.getText().isBlank()) {
                                    if (!(k.getText().equals(".") && prev.equals("field")) && !(k.getText().equals(")") && prev.equals("field"))) {
                                        prevOff = -1;
                                    }
                                    prev = k.getText().equals(")") && prev.equals("field") ? "field" : k.getText();
                                    if (k instanceof ghidra.app.decompiler.ClangVariableToken && k.getHighVariable() != null
                                        && libsPointer(k.getHighVariable().getDataType())) {
                                        kt = k.getHighVariable().getDataType();
                                    }
                                }
                                // (an index or an added constant on a typed pointer or array counts its elements: the
                                // element size is written after it, /*x0x98*/; inside a struct's array field, the
                                // constant's byte offset from the pointer too, /*=+0x58*/)
                                int sc = scale(kt);
                                int n1 = sc > 0 ? nextTok(toks, ti) : -1;
                                if (n1 > 0 && toks.get(n1).getText().equals("[")) {
                                    int depth = 0, j = n1;
                                    for (; j < toks.size(); j++) {
                                        String x = toks.get(j).getText();
                                        depth += x.equals("[") ? 1 : x.equals("]") ? -1 : 0;
                                        if (depth == 0) {
                                            break;
                                        }
                                    }
                                    if (j < toks.size()) {
                                        for (int x = ti + 1; x <= j; x++) {
                                            t.append(toks.get(x).getText());
                                        }
                                        if (sc != 1) {
                                            t.append(String.format("/*x%#x*/", sc));
                                        }
                                        ti = j;
                                    }
                                } else if (n1 > 0 && (toks.get(n1).getText().equals("+") || toks.get(n1).getText().equals("-"))) {
                                    int n2 = nextTok(toks, n1);
                                    if (n2 > 0 && toks.get(n2).getText().equals("(")) {
                                        // (a parenthesized operand: through its closing parenthesis)
                                        int depth = 0, j = n2;
                                        for (; j < toks.size(); j++) {
                                            String x = toks.get(j).getText();
                                            depth += x.equals("(") ? 1 : x.equals(")") ? -1 : 0;
                                            if (depth == 0) {
                                                break;
                                            }
                                        }
                                        n2 = j < toks.size() ? j : -1;
                                    }
                                    int n3 = n2 < 0 ? -1 : nextTok(toks, n2);
                                    // (only a lone operand: x + c, not x + c * d)
                                    if (n2 > 0 && (n3 < 0 || !toks.get(n3).getText().matches("[*/%\\[(.]|->"))) {
                                        for (int x = ti + 1; x <= n2; x++) {
                                            t.append(toks.get(x).getText());
                                        }
                                        Long c = constOf(toks.get(n2));
                                        if (inStruct && c != null && prevOff >= 0) {
                                            t.append(String.format("/*=+%#x*/", prevOff + (toks.get(n1).getText().equals("-") ? -c : c) * sc));
                                        } else if (sc != 1) {
                                            t.append(String.format("/*x%#x*/", sc));
                                        }
                                        ti = n2;
                                    }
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
