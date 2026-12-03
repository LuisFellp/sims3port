// Ghidra script: label import slots of the mapped .s3e image. Arg: slots file ("0xADDR name" lines).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.nio.file.*;

public class LabelImports extends GhidraScript {
    @Override
    public void run() throws Exception {
        for (String line : Files.readAllLines(Paths.get(getScriptArgs()[0]))) {
            String[] p = line.trim().split("\s+");
            if (p.length < 2) continue;
            var a = toAddr(Long.decode(p[0]));
            createLabel(a, "PTR_" + p[1], true, SourceType.USER_DEFINED);
            try { createDWord(a); } catch (Exception e) { }
        }
    }
}
