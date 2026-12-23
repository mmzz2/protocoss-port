// Watcom C/C++ 32비트 레지스터 호출 규약을 프로그램에 추가하고 모든 함수에 적용한다.
//
// Watcom 기본 규약: 인자를 EAX, EDX, EBX, ECX 순서로 넘기고 나머지는 스택(호출된 쪽이 정리).
// 반환은 EAX (64비트는 EDX:EAX). 호출된 쪽은 EAX 외의 레지스터를 보존한다.
// 이 규약을 모르면 디컴파일 결과에서 인자가 모두 사라진다.
//@category Protocoss

import ghidra.app.script.GhidraScript;
import ghidra.program.database.SpecExtension;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Function.FunctionUpdateType;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.listing.Variable;
import ghidra.program.model.symbol.SourceType;

import java.util.ArrayList;

public class ProtocossWatcom extends GhidraScript {

    static final String NAME = "__watcall";

    static final String PROTOTYPE = """
        <prototype name="__watcall" extrapop="unknown" stackshift="4">
          <input>
            <pentry minsize="1" maxsize="4"><register name="EAX"/></pentry>
            <pentry minsize="1" maxsize="4"><register name="EDX"/></pentry>
            <pentry minsize="1" maxsize="4"><register name="EBX"/></pentry>
            <pentry minsize="1" maxsize="4"><register name="ECX"/></pentry>
            <pentry minsize="1" maxsize="500" align="4"><addr offset="4" space="stack"/></pentry>
          </input>
          <output>
            <pentry minsize="1" maxsize="4"><register name="EAX"/></pentry>
            <pentry minsize="5" maxsize="8"><addr space="join" piece1="EDX" piece2="EAX"/></pentry>
          </output>
          <unaffected>
            <register name="EBX"/>
            <register name="ECX"/>
            <register name="EDX"/>
            <register name="ESI"/>
            <register name="EDI"/>
            <register name="EBP"/>
            <register name="ESP"/>
            <register name="DF"/>
          </unaffected>
        </prototype>
        """;

    @Override
    protected void run() throws Exception {
        if (currentProgram.getCompilerSpec().getCallingConvention(NAME) == null) {
            new SpecExtension(currentProgram).addReplaceCompilerSpecExtension(PROTOTYPE, monitor);
        }
        int count = 0;
        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        while (it.hasNext()) {
            Function f = it.next();
            if (f.getSignatureSource() == SourceType.USER_DEFINED) {
                continue;  // 사람이 정한 시그니처는 건드리지 않는다.
            }
            // 자동 분석이 cdecl 기준으로 확정한 "인자 없음" 시그니처를 풀어, 디컴파일러가 다시 추론하게 한다.
            f.replaceParameters(new ArrayList<Variable>(), FunctionUpdateType.DYNAMIC_STORAGE_ALL_PARAMS,
                true, SourceType.DEFAULT);
            f.setCallingConvention(NAME);
            f.setSignatureSource(SourceType.DEFAULT);
            count++;
        }
        println("__watcall applied to " + count + " functions");
    }
}
