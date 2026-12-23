import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import java.io.*;

// Generic read-only function inventory exporter.
public class ExportFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        File output = new File(getScriptArgs()[0]);
        FunctionManager fm = currentProgram.getFunctionManager();
        try (PrintWriter out = new PrintWriter(output, "UTF-8")) {
            out.println("Program: " + currentProgram.getName());
            out.println("Language: " + currentProgram.getLanguageID());
            out.println("Image base: " + currentProgram.getImageBase());
            out.println("Function count: " + fm.getFunctionCount());
            out.println("\nMEMORY BLOCKS");
            for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
                out.printf("%s\t%s\t%s\t%d%n", b.getName(), b.getStart(), b.getEnd(), b.getSize());
            }
            out.println("\nFUNCTIONS");
            out.println("Address\tName\tSize\tConvention\tReferences");
            FunctionIterator it = fm.getFunctions(true);
            while (it.hasNext()) {
                monitor.checkCancelled();
                Function f = it.next();
                int refs = currentProgram.getReferenceManager().getReferenceCountTo(f.getEntryPoint());
                out.printf("%s\t%s\t%d\t%s\t%d%n", f.getEntryPoint(), f.getName(),
                    f.getBody().getNumAddresses(), f.getCallingConventionName(), refs);
            }
        }
        println("Exported " + fm.getFunctionCount() + " functions");
    }
}
