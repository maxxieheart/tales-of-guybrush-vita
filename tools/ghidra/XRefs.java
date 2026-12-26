// Lists the references to the given addresses (from Ghidra's analysis): for each, the referring
// instruction's address, the function it is in, and the kind of reference.
// Usage (headless, -postScript): XRefs.java <out.txt> <hexaddr>...
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;

import java.io.PrintWriter;

public class XRefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        try (PrintWriter out = new PrintWriter(args[0])) {
            for (int i = 1; i < args.length; i++) {
                Address a = toAddr(Long.parseLong(args[i], 16));
                out.println("== " + a);
                for (Reference r : getReferencesTo(a)) {
                    Address from = r.getFromAddress();
                    Function f = getFunctionContaining(from);
                    out.println(from + "\t" + (f == null ? "?" : f.getName(true)) + "\t" + r.getReferenceType());
                }
            }
        }
    }
}
