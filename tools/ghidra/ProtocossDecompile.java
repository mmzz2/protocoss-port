// 분석용 디컴파일 덤프. analyzeHeadless 의 -postScript 로 실행한다 (tools/ghidra_decompile.py 참고).
//
// 인자: <출력 파일> <대상 목록 파일 (한 줄에 하나, UTF-8)>
//   0x<주소>      그 주소를 포함하는 함수
//   ref:0x<주소>  그 주소(데이터)를 참조하는 함수
//   callers:0x<주소>  그 함수를 부르는 함수
//   그 밖          그 문자열(ASCII)을 참조하는 함수
// 결과는 원본 코드에서 나온 것이므로 work/ 아래에만 둔다.
//@category Protocoss

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.Reference;

import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

public class ProtocossDecompile extends GhidraScript {

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length != 2) {
            throw new IllegalArgumentException("usage: ProtocossDecompile.java <out> <targets file>");
        }
        // 대상은 파일로 받는다 (Windows 배치 파일이 특수 문자가 든 인자를 망가뜨린다).
        List<String> targets = Files.readAllLines(Path.of(args[1]), StandardCharsets.UTF_8);
        Map<Function, String> functions = new LinkedHashMap<>();
        for (String target : targets) {
            if (target.isEmpty()) {
                continue;
            }
            if (target.startsWith("range:0x")) {
                // range:0xA-0xB: 그 사이에 시작하는 함수 전부
                String[] ab = target.substring(6).split("-");
                Address a = toAddr(Long.parseLong(ab[0].substring(2), 16));
                Address b = toAddr(Long.parseLong(ab[1].substring(2), 16));
                for (Function f : currentProgram.getFunctionManager().getFunctions(a, true)) {
                    if (f.getEntryPoint().compareTo(b) >= 0) {
                        break;
                    }
                    functions.putIfAbsent(f, target);
                }
            } else if (target.startsWith("tree:0x")) {
                // tree:0xA: 그 함수와 거기서 부르는 함수 전부 (재귀)
                Function root = getFunctionContaining(toAddr(Long.parseLong(target.substring(7), 16)));
                java.util.ArrayDeque<Function> todo = new java.util.ArrayDeque<>();
                if (root != null) {
                    todo.add(root);
                }
                while (!todo.isEmpty()) {
                    Function f = todo.poll();
                    if (functions.putIfAbsent(f, target) != null) {
                        continue;
                    }
                    for (Function c : f.getCalledFunctions(monitor)) {
                        if (!functions.containsKey(c)) {
                            todo.add(c);
                        }
                    }
                }
            } else if (target.startsWith("callers:0x")) {
                Function callee = getFunctionContaining(toAddr(Long.parseLong(target.substring(10), 16)));
                if (callee != null) {
                    for (Function f : callee.getCallingFunctions(monitor)) {
                        functions.putIfAbsent(f, target);
                    }
                }
            } else if (target.startsWith("ref:0x")) {
                long value = Long.parseLong(target.substring(6), 16);
                for (Function f : functionsReferencingAddress(value)) {
                    functions.putIfAbsent(f, target);
                }
            } else if (target.startsWith("0x")) {
                Address addr = toAddr(Long.parseLong(target.substring(2), 16));
                Function f = getFunctionContaining(addr);
                if (f == null) {
                    disassemble(addr);
                    f = createFunction(addr, null);
                }
                if (f != null) {
                    functions.putIfAbsent(f, target);
                } else {
                    println("no function at " + target);
                }
            } else {
                for (Function f : functionsReferencingString(target)) {
                    functions.putIfAbsent(f, "\"" + target + "\"");
                }
            }
        }

        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        try (PrintWriter out = new PrintWriter(args[0], StandardCharsets.UTF_8)) {
            for (Map.Entry<Function, String> e : functions.entrySet()) {
                Function f = e.getKey();
                DecompileResults r = decomp.decompileFunction(f, 120, monitor);
                out.println("// ===== " + f.getName() + " @ " + f.getEntryPoint() + "  (from " + e.getValue() + ")");
                out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// decompile failed: " + r.getErrorMessage());
            }
        }
        println("decompiled " + functions.size() + " functions -> " + args[0]);
    }

    private Set<Function> functionsReferencingAddress(long value) {
        Set<Function> result = new LinkedHashSet<>();
        for (Reference ref : getReferencesTo(toAddr(value))) {
            Function f = getFunctionContaining(ref.getFromAddress());
            if (f != null) {
                result.add(f);
            }
        }
        for (Instruction insn : currentProgram.getListing().getInstructions(true)) {
            for (int op = 0; op < insn.getNumOperands(); op++) {
                Scalar sc = insn.getScalar(op);
                if (sc != null && sc.getUnsignedValue() == value) {
                    Function f = getFunctionContaining(insn.getAddress());
                    if (f != null) {
                        result.add(f);
                    }
                }
            }
        }
        if (result.isEmpty()) {
            println("no reference to " + Long.toHexString(value));
        }
        return result;
    }

    private Set<Function> functionsReferencingString(String text) throws Exception {
        Set<Function> result = new LinkedHashSet<>();
        byte[] needle = text.getBytes(StandardCharsets.ISO_8859_1);
        Address start = currentProgram.getMinAddress();
        while (true) {
            Address hit = find(start, needle);
            if (hit == null) {
                break;
            }
            // 문자열 앞에 NUL이 아닌 바이트가 붙어 있을 수 있으므로, 앞의 NUL 다음부터 일치 지점까지를
            // 모두 시작 후보로 보고 참조를 찾는다.
            Address first = hit;
            while (getByte(first.subtract(1)) != 0 && hit.subtract(first) < 64) {
                first = first.subtract(1);
            }
            Set<Long> candidates = new LinkedHashSet<>();
            for (Address s = first; s.compareTo(hit) <= 0; s = s.add(1)) {
                candidates.add(s.getOffset());
                for (Reference ref : getReferencesTo(s)) {
                    Function f = getFunctionContaining(ref.getFromAddress());
                    if (f != null) {
                        result.add(f);
                    }
                }
            }
            if (result.isEmpty()) {
                // 참조가 잡히지 않았으면 즉치값으로 주소를 쓰는 명령을 찾는다.
                for (Instruction insn : currentProgram.getListing().getInstructions(true)) {
                    for (int op = 0; op < insn.getNumOperands(); op++) {
                        Scalar sc = insn.getScalar(op);
                        if (sc != null && candidates.contains(sc.getUnsignedValue())) {
                            Function f = getFunctionContaining(insn.getAddress());
                            if (f != null) {
                                result.add(f);
                            }
                        }
                    }
                }
            }
            start = hit.add(1);
        }
        if (result.isEmpty()) {
            println("no reference to \"" + text + "\"");
        }
        return result;
    }
}
