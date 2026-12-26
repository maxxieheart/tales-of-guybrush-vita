// Dump every MetaClassDescription's member list from the iPad build by emulating its builder.
// Each class T has T::InternalGetMetaClassDescription(MetaClassDescription*) (called once from
// MetaClassDescription_Typed<T>::GetMetaClassDescription after Initialize); it fills static
// MetaMemberDescription records and installs special meta operations. This script runs each
// builder in Ghidra's p-code emulator with r0 = a scratch descriptor, stubs every call
// (InstallSpecializedMetaOperation is recorded; a call to a GetMetaClassDescription returns a
// tagged fake pointer naming the callee), then walks the member chain.
//
// MetaClassDescription (iPad): +0x10 flags, +0x14 size, +0x1c first member, +0x28 vtable/ops.
// MetaMemberDescription: +0 name (char*), +4 offset, +8 flags, +0xc host class, +0x10 next,
//                        +0x18 member type (pointer to its MetaClassDescription getter/storage).
//
// Usage (read-only):
//   analyzeHeadless ghidra tomi_ios -process MonkeyIsland101 -readOnly -noanalysis
//       -scriptPath tools/ghidra -postScript DumpMetaDescs.java out/meta_descs.tsv
// Output lines:
//   C <class> <builder addr> flags=<hex> ops=<op:fn,...>
//   M <class> <index> <name> off=<hex> flags=<hex> type=<symbol or hex>
//@category tomi-vita
import ghidra.app.emulator.EmulatorHelper;
import ghidra.pcode.memstate.MemoryFaultHandler;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.lang.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.math.BigInteger;
import java.util.*;

public class DumpMetaDescs extends GhidraScript {
    static final long SCRATCH = 0x10000000L, STACK = 0x20000000L, RET = 0x1ebb3cL /* MetaStream::Initialize(): a lone "bx lr", used as the return address */, TAG = 0xE0000000L;
    AddressSpace sp;
    FunctionManager fm;

    Address A(long v) { return sp.getAddress(v & 0xffffffffL); }

    String symAt(long v) {
        Function f = fm.getFunctionAt(A(v & ~1L));
        if (f != null) return f.getName(true);
        Symbol s = currentProgram.getSymbolTable().getPrimarySymbol(A(v));
        return s != null ? s.getName(true) : String.format("0x%x", v);
    }

    long rd32(EmulatorHelper e, long a) {
        byte[] b = e.readMemory(A(a), 4);
        return (b[0] & 0xffL) | (b[1] & 0xffL) << 8 | (b[2] & 0xffL) << 16 | (b[3] & 0xffL) << 24;
    }

    String cstr(EmulatorHelper e, long a) {
        if (a == 0) return "(null)";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < 200; i++) {
            byte b = e.readMemory(A(a + i), 1)[0];
            if (b == 0) break;
            sb.append((char) (b & 0xff));
        }
        return sb.toString();
    }

    boolean condTrue(EmulatorHelper e, String c) throws Exception {
        if (c.isEmpty() || c.equals("al")) return true;
        boolean n = e.readRegister("NG").signum() != 0, z = e.readRegister("ZR").signum() != 0;
        boolean cy = e.readRegister("CY").signum() != 0, v = e.readRegister("OV").signum() != 0;
        switch (c) {
            case "eq": return z;          case "ne": return !z;
            case "cs": case "hs": return cy; case "cc": case "lo": return !cy;
            case "mi": return n;          case "pl": return !n;
            case "vs": return v;          case "vc": return !v;
            case "hi": return cy && !z;   case "ls": return !cy || z;
            case "ge": return n == v;     case "lt": return n != v;
            case "gt": return !z && n == v; case "le": return z || n != v;
        }
        throw new Exception("condition " + c);
    }

    void stub(EmulatorHelper e, long callee, StringBuilder ops) throws Exception {
        String name = symAt(callee);
        if (name.contains("InstallSpecializedMetaOperation")) {
            long op = e.readRegister("r1").longValue();
            ops.append(String.format("%d:%s,", rd32(e, op), symAt(rd32(e, op + 4))));
            e.writeRegister("r0", 0);
        } else if (name.contains("GetMetaClassDescription")) {
            e.writeRegister("r0", TAG | (callee & 0x0fffffffL));
        } else {
            e.writeRegister("r0", 0);
        }
    }

    /** Runs f with r0 = arg until it returns; calls are stubbed. Returns r0. */
    long emulate(EmulatorHelper e, Function f, Register tmode, long arg, StringBuilder ops) throws Exception {
        e.writeRegister("r0", arg);
        e.writeRegister("sp", STACK);
        e.writeRegister("lr", RET);
        if (tmode != null) {
            RegisterValue rv = currentProgram.getProgramContext().getRegisterValue(tmode, f.getEntryPoint());
            boolean thumb = rv != null && rv.hasValue() && rv.getUnsignedValue().intValue() == 1;
            e.setContextRegister(tmode, BigInteger.valueOf(thumb ? 1 : 0));
        }
        e.writeRegister(e.getPCRegister(), f.getEntryPoint().getOffset());
        Listing listing = currentProgram.getListing();
        for (int steps = 0; steps < 200000; steps++) {
            long pc = e.getExecutionAddress().getOffset();
            if (pc == RET || pc == (RET | 1)) return e.readRegister("r0").longValue();
            if (!f.getBody().contains(A(pc))) {
                long lr = e.readRegister("lr").longValue();
                stub(e, pc, ops);
                if (lr == RET || lr == (RET | 1)) return e.readRegister("r0").longValue();
                e.writeRegister(e.getPCRegister(), lr & ~1L);
                continue;
            }
            Instruction ins = listing.getInstructionAt(A(pc));
            if (ins == null) throw new Exception(String.format("no instruction at %x", pc));
            String mn = ins.getMnemonicString().toLowerCase(), txt = ins.toString().toLowerCase();
            boolean isRet = mn.startsWith("bx") || ((mn.startsWith("pop") || mn.startsWith("ldm")) && txt.contains("pc"));
            if (isRet) {
                String base = mn.startsWith("bx") ? "bx" : mn.startsWith("pop") ? "pop" : mn.substring(0, Math.min(mn.length(), 5));
                if (mn.startsWith("ldm")) base = mn.replaceAll("(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)$", "");
                String cond = mn.substring(base.length());
                if (condTrue(e, cond)) return e.readRegister("r0").longValue();
                e.writeRegister(e.getPCRegister(), ins.getMaxAddress().getOffset() + 1);   // not taken
                continue;
            }
            if (mn.equals("blx")) {
                long target;
                Object[] o = ins.getOpObjects(0);
                if (o.length > 0 && o[0] instanceof Register) target = e.readRegister((Register) o[0]).longValue();
                else { Address[] fl = ins.getFlows(); target = fl.length > 0 ? fl[0].getOffset() : 0; }
                e.writeRegister("lr", ins.getMaxAddress().getOffset() + 1);
                stub(e, target & ~1L, ops);
                e.writeRegister(e.getPCRegister(), ins.getMaxAddress().getOffset() + 1);
                continue;
            }
            if (!e.step(monitor)) throw new Exception(String.format("step failed at %x: %s", pc, e.getLastError()));
        }
        throw new Exception("did not return");
    }

    @Override
    protected void run() throws Exception {
        String out = getScriptArgs()[0];
        sp = currentProgram.getAddressFactory().getDefaultAddressSpace();
        fm = currentProgram.getFunctionManager();
        Register tmode = currentProgram.getRegister("TMode");
        List<Function> builders = new ArrayList<>();
        for (Function f : fm.getFunctions(true))
            if (f.getName().equals("InternalGetMetaClassDescription")) builders.add(f);
        println("builders: " + builders.size());
        int ok = 0, bad = 0;
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(out), "UTF-8"))) {
            for (Function f : builders) {
                if (monitor.isCancelled()) break;
                String cls = f.getParentNamespace().getName(true);
                EmulatorHelper e = new EmulatorHelper(currentProgram);
                e.setMemoryFaultHandler(new MemoryFaultHandler() {   // uninitialised memory (bss, stack) reads as zero
                    public boolean uninitializedRead(Address a, int size, byte[] buf, int off) { return true; }
                    public boolean unknownAddress(Address a, boolean write) { return false; }
                });
                try {
                    e.writeMemory(A(SCRATCH), new byte[0x80]);
                    long entry = f.getEntryPoint().getOffset();
                    StringBuilder ops = new StringBuilder();
                    emulate(e, f, tmode, SCRATCH, ops);
                    w.printf("C\t%s\t%08x\tflags=%x\tsize=%x\tops=%s%n", cls, entry, rd32(e, SCRATCH + 0x10),
                             rd32(e, SCRATCH + 0x14), ops);
                    long m = rd32(e, SCRATCH + 0x1c);
                    for (int i = 0; m != 0 && i < 500; i++) {
                        long t = rd32(e, m + 0x18);
                        String type = (t & 0xf0000000L) == TAG ? symAt(t & 0x0fffffffL) : symAt(t);
                        w.printf("M\t%s\t%d\t%s\toff=%x\tflags=%x\ttype=%s%n", cls, i, cstr(e, rd32(e, m)),
                                 rd32(e, m + 4), rd32(e, m + 8), type);
                        m = rd32(e, m + 0x10);
                    }
                    ok++;
                } catch (Exception ex) {
                    w.printf("E\t%s\t%08x\t%s%n", cls, f.getEntryPoint().getOffset(), ex.getMessage());
                    bad++;
                } finally {
                    e.dispose();
                }
            }
        }
        println("ok " + ok + ", failed " + bad);
        // pass 2: every MetaClassDescription_Typed<T>::GetMetaClassDescription() -> flags, size
        int ok2 = 0, bad2 = 0;
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(out, true), "UTF-8"))) {
            for (Function f : fm.getFunctions(true)) {
                if (monitor.isCancelled()) break;
                if (!f.getName().equals("GetMetaClassDescription")) continue;
                String ns = f.getParentNamespace().getName(true);
                if (!ns.startsWith("MetaClassDescription_Typed<")) continue;
                String type = ns.substring("MetaClassDescription_Typed<".length(), ns.length() - 1);
                EmulatorHelper e = new EmulatorHelper(currentProgram);
                e.setMemoryFaultHandler(new MemoryFaultHandler() {
                    public boolean uninitializedRead(Address a, int size, byte[] buf, int off) { return true; }
                    public boolean unknownAddress(Address a, boolean write) { return false; }
                });
                try {
                    long r0 = emulate(e, f, tmode, 0, new StringBuilder());
                    w.printf("T	%s	%08x	flags=%x	size=%x%n", type, r0, rd32(e, r0 + 0x10) & ~0x20000000L, rd32(e, r0 + 0x14));
                    ok2++;
                } catch (Exception ex) {
                    w.printf("E	%s	%08x	%s%n", type, f.getEntryPoint().getOffset(), ex.getMessage());
                    bad2++;
                } finally { e.dispose(); }
            }
        }
        println("types ok " + ok2 + ", failed " + bad2);
    }
}
