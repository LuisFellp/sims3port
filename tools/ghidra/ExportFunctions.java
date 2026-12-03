// Ghidra headless script: export every function as "entry thumb name start-end[,start-end...]".
// Args: <outfile>. thumb = value of the TMode context register at the entry (0 ARM, 1 Thumb).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import java.io.*;
import java.math.BigInteger;

public class ExportFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        PrintWriter out = new PrintWriter(new FileWriter(args[0]));
        Register tmode = currentProgram.getRegister("TMode");
        int n = 0;
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            if (f.isExternal() || f.isThunk() && f.getBody().getNumAddresses() == 0) continue;
            Address e = f.getEntryPoint();
            int thumb = 0;
            if (tmode != null) {
                BigInteger v = currentProgram.getProgramContext().getValue(tmode, e, false);
                if (v != null) thumb = v.intValue();
            }
            StringBuilder sb = new StringBuilder();
            for (AddressRange r : f.getBody()) {
                if (sb.length() > 0) sb.append(',');
                sb.append(String.format("%08x-%08x", r.getMinAddress().getOffset(), r.getMaxAddress().getOffset() + 1));
            }
            out.println(String.format("%08x %d %s %s", e.getOffset(), thumb, f.getName(), sb));
            n++;
        }
        out.close();
        println("exported " + n + " functions");
    }
}
