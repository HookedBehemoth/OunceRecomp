// retypes.py's Ghidra side: the program (types.so, libs' headers and retypes.py's typedefs as DWARF) imported as data
// types, each GUEST_CLASS's vtable pointer typed as its Vt_ struct, and every type written to a data type archive.
// Args: <out.gdt> <report>: the report (retypes.py's notes) gets this script's own notes appended.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.bin.format.dwarf.DWARFImportOptions;
import ghidra.app.util.bin.format.dwarf.DWARFImporter;
import ghidra.app.util.bin.format.dwarf.DWARFProgram;
import ghidra.program.model.data.*;

import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Map;

public class RetypesExport extends GhidraScript {
    private final List<String> notes = new ArrayList<>();

    static String qualified(DataType d) {
        String p = d.getCategoryPath().getPath().replaceFirst("^/DWARF(/_UNCATEGORIZED_)?", "");
        String ns = p.isEmpty() ? "" : p.substring(1).replace("/", "::") + "::";
        return ns + d.getName();
    }

    static String ident(String q) {
        return q.replace("::", "_").replaceAll("\\W", "_");
    }

    // (the vtable pointer at the struct's start typed as vt; a base class or a first member struct there is
    // flattened into the struct, so no other class's copy of that base changes)
    private boolean placeVt(Structure s, DataType vtp, String cls, int depth) {
        if (depth > 8) {
            return false;
        }
        s.setPackingEnabled(false);
        if (s.isZeroLength() || s.getNumDefinedComponents() == 0) {
            s.deleteAll();
            s.add(vtp, "vt", "GUEST_VIRTUALs of " + cls);
            return true;
        }
        DataTypeComponent c = s.getComponentContaining(0);
        if (c == null || c.getOffset() != 0) {
            return false;
        }
        DataType t = c.getDataType();
        if (t instanceof TypeDef) {
            t = ((TypeDef) t).getBaseDataType();
        }
        if (t instanceof Structure && t.getLength() > 0) {
            Structure in = (Structure) t;
            int room = c.getLength();
            s.clearAtOffset(0);
            for (DataTypeComponent k : in.getDefinedComponents()) {
                // (a base's tail padding can hold the derived class's members: only what lies in the base's room)
                if (k.getLength() == 0 || k.isBitFieldComponent() || k.getOffset() + k.getLength() > room) {
                    continue;
                }
                try {
                    s.replaceAtOffset(k.getOffset(), k.getDataType(), k.getLength(), k.getFieldName(), k.getComment());
                } catch (IllegalArgumentException e) {
                    notes.add("VTFLAT " + cls + ": " + k.getFieldName() + " not flattened: " + e.getMessage());
                }
            }
            return placeVt(s, vtp, cls, depth + 1);
        }
        if (c.getLength() == 8) {
            String was = c.getFieldName();
            s.replaceAtOffset(0, vtp, 8, "vt", "GUEST_VIRTUALs of " + cls + (was != null ? " (libs: " + was + ")" : ""));
            return true;
        }
        if (t instanceof Array && c.getLength() > 8 && ((Array) t).getElementLength() == 1) {
            String was = c.getFieldName();
            int n = c.getLength();
            s.clearAtOffset(0);
            s.replaceAtOffset(0, vtp, 8, "vt", "GUEST_VIRTUALs of " + cls);
            s.replaceAtOffset(8, new ArrayDataType(((Array) t).getDataType(), n - 8, 1), n - 8, was, null);
            return true;
        }
        return false;
    }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        DWARFImportOptions o = new DWARFImportOptions();
        o.setImportFuncs(false);
        o.setOutputSourceLocationInfo(false);
        o.setOutputDIEInfo(false);
        o.setOrganizeTypesBySourceFile(false);
        // (explicit offsets, as DWARF gives them: no packing to recompute a layout from)
        o.setTryPackDataTypes(false);
        DataTypeManager dtm = currentProgram.getDataTypeManager();
        int tx = currentProgram.startTransaction("retypes");
        try {
            // (no vtable from libs' C++ virtual functions: those are libs' own host vtables, in libs' order, not the
            // game's; only GUEST_VIRTUAL slots, which the lift checks against the game's vtables, become Vt_ structs)
            try (DWARFProgram p = new DWARFProgram(currentProgram, o, monitor)) {
                p.init(monitor);
                new DWARFImporter(p, monitor).performImport();
            }
            Map<String, Structure> byIdent = new HashMap<>();
            List<Structure> vts = new ArrayList<>();
            Iterator<Structure> si = dtm.getAllStructures();
            while (si.hasNext()) {
                Structure s = si.next();
                String q = qualified(s);
                if (q.startsWith("retypes::Vt_")) {
                    vts.add(s);
                } else if (q.contains(".conflict")) {
                    notes.add("CONFLICT " + q.replaceAll("\\.conflict\\d*", "") + ": libs defines it twice, differently (" + q + " is the second)");
                } else {
                    byIdent.put(ident(q), s);
                }
            }
            for (Structure v : vts) {
                String id = v.getName().substring(3);
                Structure s = byIdent.get(id);
                if (s == null) {
                    notes.add("NOVT " + v.getName() + ": no class of that name");
                    continue;
                }
                try {
                    if (!placeVt(s, new PointerDataType(v, 8, dtm), qualified(s), 0)) {
                        notes.add("NOVT " + qualified(s) + ": no 8-byte field at its start for the vtable pointer");
                    }
                } catch (Exception e) {
                    notes.add("NOVT " + qualified(s) + ": " + e.getMessage());
                }
            }
        } finally {
            currentProgram.endTransaction(tx, true);
        }
        File f = new File(a[0]);
        f.delete();
        FileDataTypeManager fdm = FileDataTypeManager.createFileArchive(f);
        // (an LP64 archive, as the program: pointers stay 8 bytes)
        fdm.setProgramArchitecture(currentProgram.getLanguage(), currentProgram.getCompilerSpec().getCompilerSpecID(),
                                   ghidra.program.model.data.StandAloneDataTypeManager.LanguageUpdateOption.CLEAR, monitor);
        int ftx = fdm.startTransaction("retypes");
        int n = 0;
        Iterator<DataType> it = dtm.getAllDataTypes();
        while (it.hasNext()) {
            DataType d = it.next();
            if (!d.getCategoryPath().getPath().startsWith("/DWARF") || d instanceof Pointer || d instanceof Array) {
                continue;
            }
            fdm.addDataType(d, DataTypeConflictHandler.REPLACE_HANDLER);
            n++;
        }
        fdm.endTransaction(ftx, true);
        fdm.save();
        fdm.close();
        try (PrintWriter w = new PrintWriter(new FileWriter(a[1], true))) {
            for (String l : notes) {
                w.println(l);
            }
            w.println("TYPES " + n);
        }
    }
}
