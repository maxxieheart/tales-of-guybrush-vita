// Check and complete the iPad build's names, and tag every function with its source file.
// The Mach-O loader already reads the executable's own symbol table; this script
//  1. makes sure every function symbol of MonkeyIsland101_symbols.tsv (types t/T) has a
//     function at its address (creates it if analysis missed it),
//  2. adds a function tag per source file from function_sources.tsv (e.g. "GameEngine/LuaAgent.cpp"),
//     so the Symbol Tree / Functions window can filter by module,
//  3. prints counts.
// Usage (headless postScript, NOT -readOnly):
//   ApplySymbols.java <MonkeyIsland101_symbols.tsv> <function_sources.tsv>
//@category tomi-vita
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public class ApplySymbols extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] a = getScriptArgs();
        AddressSpace sp = currentProgram.getAddressFactory().getDefaultAddressSpace();
        FunctionManager fm = currentProgram.getFunctionManager();
        int present = 0, created = 0, failed = 0;
        for (String l : Files.readAllLines(Paths.get(a[0]), StandardCharsets.UTF_8)) {
            String[] p = l.split("\t", 3);
            if (p.length < 3 || !(p[1].equals("t") || p[1].equals("T"))) continue;
            Address ad = sp.getAddress(Long.parseLong(p[0], 16));
            if (fm.getFunctionAt(ad) != null) { present++; continue; }
            if (getInstructionAt(ad) == null) disassemble(ad);
            if (createFunction(ad, null) != null) created++; else failed++;
        }
        println("functions: present " + present + ", created " + created + ", failed " + failed);

        int tagged = 0;
        Map<String, Integer> perFile = new TreeMap<>();
        for (String l : Files.readAllLines(Paths.get(a[1]), StandardCharsets.UTF_8)) {
            String[] p = l.split("\t", 3);
            if (p.length < 2) continue;
            String src = p[1].replace("/TelltaleLocal/T3/Trunk/Engine/", "");
            Function f = fm.getFunctionAt(sp.getAddress(Long.parseLong(p[0], 16)));
            if (f == null) continue;
            f.addTag(src);
            perFile.merge(src, 1, Integer::sum);
            tagged++;
        }
        println("tagged " + tagged + " functions with " + perFile.size() + " source files");
    }
}
