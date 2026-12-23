// tools/le_flatten.py 가 만든 평면 이미지를 원본 LE 객체 배치에 맞게 정리한다.
// analyzeHeadless 의 -preScript 로 실행하면 자동 분석 전에 메모리 블록과 엔트리가 잡힌다.
//
// 인자: <flat.json 경로>
//@category Protocoss

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.SourceType;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class ProtocossLeSetup extends GhidraScript {

    private record LeObject(int index, long base, long size, boolean exec, boolean write) {}

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length != 1) {
            throw new IllegalArgumentException("usage: ProtocossLeSetup.java <flat.json>");
        }
        String json = Files.readString(Path.of(args[0]));
        long entry = longField(json, "entry");
        List<LeObject> objects = parseObjects(json);

        Memory memory = currentProgram.getMemory();
        // 객체 경계마다 블록을 나눈다.
        for (LeObject obj : objects) {
            Address start = toAddr(obj.base());
            MemoryBlock block = memory.getBlock(start);
            if (block != null && !block.getStart().equals(start)) {
                memory.split(block, start);
            }
        }
        for (LeObject obj : objects) {
            MemoryBlock block = memory.getBlock(toAddr(obj.base()));
            block.setName("obj" + obj.index() + (obj.exec() ? "_code" : "_data"));
            block.setPermissions(true, obj.write(), obj.exec());
        }

        Address entryAddr = toAddr(entry);
        currentProgram.getSymbolTable().createLabel(entryAddr, "entry", SourceType.USER_DEFINED);
        currentProgram.getSymbolTable().addExternalEntryPoint(entryAddr);
        disassemble(entryAddr);
        createFunction(entryAddr, "entry");

        // Watcom 코드는 함수 테이블과 간접 호출이 많아 기본 분석만으로는 함수를 많이 놓친다.
        // 재배치 정보에서 나온 코드 주소를 미리 디스어셈블하고, 데이터에서 가리키는 곳은 함수로 만든다.
        int made = 0;
        for (long a : longArray(json, "code_refs_from_code")) {
            disassemble(toAddr(a));
        }
        for (long a : longArray(json, "code_refs_from_data")) {
            Address addr = toAddr(a);
            disassemble(addr);
            if (getFunctionAt(addr) == null && createFunction(addr, null) != null) {
                made++;
            }
        }
        println("functions from data pointers: " + made);
        setAnalysisOption(currentProgram, "Aggressive Instruction Finder", "true");
        println("Protocoss LE setup done: " + objects.size() + " objects, entry " + entryAddr);
    }

    private static long longField(String json, String name) {
        Matcher m = Pattern.compile("\"" + name + "\"\\s*:\\s*(\\d+)").matcher(json);
        if (!m.find()) {
            throw new IllegalArgumentException("missing field " + name);
        }
        return Long.parseLong(m.group(1));
    }

    private static List<Long> longArray(String json, String name) {
        List<Long> out = new ArrayList<>();
        Matcher m = Pattern.compile("\"" + name + "\"\\s*:\\s*\\[([^\\]]*)]").matcher(json);
        if (m.find()) {
            for (String part : m.group(1).split(",")) {
                part = part.trim();
                if (!part.isEmpty()) {
                    out.add(Long.parseLong(part));
                }
            }
        }
        return out;
    }

    private static List<LeObject> parseObjects(String json) {
        List<LeObject> out = new ArrayList<>();
        Matcher m = Pattern.compile(
            "\\{\\s*\"index\":\\s*(\\d+),\\s*\"base\":\\s*(\\d+),\\s*\"size\":\\s*(\\d+),"
                + "\\s*\"executable\":\\s*(true|false),\\s*\"writable\":\\s*(true|false)\\s*}")
            .matcher(json);
        while (m.find()) {
            out.add(new LeObject(Integer.parseInt(m.group(1)), Long.parseLong(m.group(2)),
                Long.parseLong(m.group(3)), Boolean.parseBoolean(m.group(4)),
                Boolean.parseBoolean(m.group(5))));
        }
        return out;
    }
}
