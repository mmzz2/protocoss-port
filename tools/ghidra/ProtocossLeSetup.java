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
        println("Protocoss LE setup done: " + objects.size() + " objects, entry " + entryAddr);
    }

    private static long longField(String json, String name) {
        Matcher m = Pattern.compile("\"" + name + "\"\\s*:\\s*(\\d+)").matcher(json);
        if (!m.find()) {
            throw new IllegalArgumentException("missing field " + name);
        }
        return Long.parseLong(m.group(1));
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
