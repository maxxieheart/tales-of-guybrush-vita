// List the functions starting in an address range: address, size in bytes, name.
//   analyzeHeadless <projdir> <project> -process <file> -readOnly -noanalysis -scriptPath tools/ghidra
//       -postScript ListFuncs.java <out.txt> <start hex> <end hex>
//@category tomi-vita
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import java.io.*;

public class ListFuncs extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        AddressSpace sp = currentProgram.getAddressFactory().getDefaultAddressSpace();
        Address lo = sp.getAddress(Long.parseLong(a[1], 16)), hi = sp.getAddress(Long.parseLong(a[2], 16));
        try (PrintWriter w = new PrintWriter(new FileWriter(a[0]))) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(new AddressSet(lo, hi), true))
                w.printf("%s %d %s%n", f.getEntryPoint(), f.getBody().getNumAddresses(), f.getName());
        }
    }
}
