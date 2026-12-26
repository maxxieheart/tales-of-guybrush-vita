// Export per function, for Mac <-> Xbox matching (tools/formats/match_mac_xbox.py):
//   entry, name, size, calls, strings, fnptrs, globals, floats
// calls   ordered call targets (function entries)
// strings referenced C strings (\x1f-separated)
// fnptrs  ordered function entries referenced as data (callbacks stored, tables)
// globals ordered data addresses referenced that are neither strings nor functions
//         (writable memory: variables; read-only: constants)
// floats  values of 4-byte constants read from read-only memory (float literals), as %g
// Usage (headless postScript): ExportGraph2.java <out.tsv>
//@category tomi-vita
import java.io.*;
import java.util.*;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;

public class ExportGraph2 extends GhidraScript {
    @Override
    protected void run() throws Exception {
        PrintWriter out = new PrintWriter(new OutputStreamWriter(new FileOutputStream(getScriptArgs()[0]), "UTF-8"));
        Listing listing = currentProgram.getListing();
        ReferenceManager rm = currentProgram.getReferenceManager();
        FunctionManager fm = currentProgram.getFunctionManager();
        Memory mem = currentProgram.getMemory();
        boolean big = mem.isBigEndian();
        for (Function f : fm.getFunctions(true)) {
            if (monitor.isCancelled()) break;
            List<String> calls = new ArrayList<>(), strs = new ArrayList<>(), fps = new ArrayList<>(),
                globs = new ArrayList<>(), floats = new ArrayList<>();
            for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                for (Reference r : rm.getReferencesFrom(ins.getAddress())) {
                    Address to = r.getToAddress();
                    if (!to.isMemoryAddress()) continue;
                    RefType t = r.getReferenceType();
                    if (t.isCall()) {
                        Function g = fm.getFunctionAt(to);
                        if (g != null) calls.add(g.getEntryPoint().toString());
                        continue;
                    }
                    if (t.isFlow()) continue;
                    Function g = fm.getFunctionAt(to);
                    if (g != null) { fps.add(to.toString()); continue; }
                    String s = stringAt(to);
                    if (s != null) { strs.add(s); continue; }
                    MemoryBlock b = mem.getBlock(to);
                    if (b == null) continue;
                    if (!b.isWrite() || b.getName().equals("__const") || b.getName().equals("__literal4")
                            || b.getName().equals("__literal8") || b.getName().equals(".rdata")) {
                        try {
                            int bits = mem.getInt(to, big);
                            float v = Float.intBitsToFloat(bits);
                            if (!Float.isNaN(v) && !Float.isInfinite(v) && bits != 0 && Math.abs(v) > 1e-6 && Math.abs(v) < 1e9)
                                floats.add(String.format("%.6g", v));
                        } catch (Exception e) { }
                    }
                    globs.add(to.toString());
                }
            }
            out.println(f.getEntryPoint() + "\t" + f.getName() + "\t" + f.getBody().getNumAddresses()
                + "\t" + String.join(",", calls) + "\t" + String.join("\u001f", strs)
                + "\t" + String.join(",", fps) + "\t" + String.join(",", globs) + "\t" + String.join(",", floats));
        }
        out.close();
    }

    String stringAt(Address a) {
        Data d = getDataAt(a);
        if (d != null && d.hasStringValue()) {
            Object v = d.getValue();
            return v == null ? null : clean(v.toString());
        }
        try {
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < 200; i++) {
                byte b = getByte(a.add(i));
                if (b == 0) break;
                if (b < 32 || b > 126) return null;
                sb.append((char) b);
            }
            return sb.length() >= 4 ? clean(sb.toString()) : null;
        } catch (Exception e) {
            return null;
        }
    }

    String clean(String s) { return s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ').replace('\u001f', ' '); }
}
