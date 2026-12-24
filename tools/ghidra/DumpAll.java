import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import java.io.*;
public class DumpAll extends GhidraScript {
  public void run() throws Exception {
    String out = getScriptArgs()[0];
    ReferenceManager rm = currentProgram.getReferenceManager();
    PrintWriter sw = new PrintWriter(new FileWriter(out+"/strings.txt"));
    DataIterator it = currentProgram.getListing().getDefinedData(true);
    while (it.hasNext()) { Data d = it.next(); if (d.hasStringValue()) {
      sw.print(d.getAddress()+" "+d.getDefaultValueRepresentation().replace("\n","\\n")+" :");
      for (Reference r : rm.getReferencesTo(d.getAddress())) { Function f=getFunctionContaining(r.getFromAddress()); sw.print(" "+(f==null?r.getFromAddress().toString():f.getName())); }
      sw.println(); } }
    sw.close();
    DecompInterface di = new DecompInterface(); di.openProgram(currentProgram);
    PrintWriter dw = new PrintWriter(new FileWriter(out+"/decomp.c"));
    for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
      if (monitor.isCancelled()) break;
      DecompileResults r = di.decompileFunction(f, 60, monitor);
      dw.println("// ==== "+f.getName()+" @ "+f.getEntryPoint());
      if (r!=null && r.decompileCompleted()) dw.println(r.getDecompiledFunction().getC()); else dw.println("// failed");
      dw.flush();
    }
    dw.close();
  }
}
