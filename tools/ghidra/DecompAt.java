import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import java.io.*;
public class DecompAt extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs(); PrintWriter dw = new PrintWriter(new FileWriter(a[0]));
    DecompInterface di = new DecompInterface(); di.openProgram(currentProgram);
    for (int i = 1; i < a.length; i++) {
      Address ad = toAddr(Long.parseLong(a[i], 16));
      Function f = getFunctionAt(ad);
      if (f == null) { new DisassembleCommand(ad, null, true).applyTo(currentProgram); new CreateFunctionCmd(ad).applyTo(currentProgram); f = getFunctionAt(ad); }
      if (f == null) { dw.println("// no function at "+a[i]); continue; }
      DecompileResults r = di.decompileFunction(f, 120, monitor);
      dw.println("// ==== "+f.getName()+" @ "+f.getEntryPoint());
      dw.println(r!=null && r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed");
    }
    dw.close();
  }
}
