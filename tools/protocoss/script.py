"""G&M 이벤트 스크립트 (docs/formats/script.md).

근거: 로더 PROTOCOS.EXE 0x00025AA8, 인터프리터 0x00025304 와 명령 처리 함수들.

파일: u32 크기, u16 이벤트 수 n, u16 오프셋 x n, 본문(바이트마다 XOR 0x7F).
오프셋은 본문 기준이다. 본문은 1바이트 명령 + 피연산자. 워드는 u16 little-endian.
"""
import struct

# 명령: (이름, 피연산자 형식). w = 워드, s = NUL 로 끝나는 문자열(조합형), b = 바이트
OPCODES = {
    0x00: ("op00", "www"),
    0x01: ("change_event", "www"),     # 지역, 이벤트, 인자로 넘어간다 (스크립트를 끝내고 지역을 다시 연다)
    0x02: ("op02", "wwwwwwww"),
    0x03: ("say", "s"),                # 대화 (0x0001F8B0)
    0x04: ("check_orbs", ""),
    0x05: ("check_k", ""),
    0x06: ("op06", "ww"),
    0x07: ("run_external", ""),        # 페이드 아웃 후 외부 프로그램 실행 (0x00010028)
    0x08: ("fade_in", ""),
    0x09: ("fade_out", ""),
    0x0A: ("op0a", "w"),
    0x0B: ("magic_shop", "w"),
    0x0C: ("hotel", "w"),
    0x0D: ("op0d", "w"),
    0x0E: ("load_summon_skill", "ww"),  # SB_PARA.LST (0x00012688)
    0x0F: ("op0f", ""),
    0x10: ("shop", "ww"),              # 아이템/무기 상점 (0x00029A1C)
    0x11: ("op11", "www"),
    0x12: ("nop", ""),
    0x13: ("op13", "w"),
    0x14: ("op14", "w"),
    0x15: ("sfx", "w"),
    0x16: ("enter_field", "wwwwwwww"),  # 필드 진입 (0x0001F188)
    0x17: ("op17", "s"),
    0x18: ("op18", ""),
    0x19: ("op19", ""),
    0x1A: ("play_vis", "swww"),        # VIS 재생 (0x000134B8)
    0x1B: ("panorama", ""),            # #4.VIS (0x00013994)
    0xF0: ("if_var_eq_goto", "www"),   # var[a] == b 이면 c 로
    0xF1: ("return", ""),
    0xF2: ("set", "ww"),               # var[a] = b (b 의 0x8000 은 변수)
    0xF3: ("mod", "www"),              # var[a] = x % y
    0xF4: ("div", "www"),
    0xF5: ("mul", "www"),
    0xF6: ("sub", "www"),
    0xF7: ("add", "www"),
    0xF8: ("call", "w"),
    0xF9: ("skip_next_if", "wbw"),     # 조건이 참이면 바로 다음 3바이트(점프)를 건너뛴다
    0xFA: ("goto", "w"),
}
COMPARE = {0: "<", 1: "<=", 2: ">", 3: ">=", 4: "!=", 5: "=="}


class ScriptError(ValueError):
    pass


def load(data):
    """(이벤트 오프셋 목록, 본문) 을 돌려준다."""
    n = struct.unpack_from("<H", data, 4)[0]
    offsets = list(struct.unpack_from(f"<{n}H", data, 6))
    body = bytes(b ^ 0x7F for b in data[6 + 2 * n:])
    return offsets, body


def operand(v):
    return f"var[{v & 0x7FFF}]" if v & 0x8000 else str(v)


def decode_at(body, p):
    """p 위치의 명령 하나를 (다음 위치, 이름, 피연산자 목록) 으로 푼다."""
    if p >= len(body):
        raise ScriptError(f"out of range at {p:#x}")
    op = body[p]
    if op not in OPCODES:
        raise ScriptError(f"unknown opcode {op:#04x} at {p:#x}")
    name, form = OPCODES[op]
    q = p + 1
    args = []
    for kind in form:
        if kind == "w":
            args.append(struct.unpack_from("<H", body, q)[0])
            q += 2
        elif kind == "b":
            args.append(body[q])
            q += 1
        else:
            end = body.index(0, q)
            args.append(body[q:end])
            q = end + 1
    return q, op, name, args


def format_instruction(op, name, args):
    if op == 0x03 or op == 0x17:
        return f'{name} "{args[0].decode("johab", errors="replace")}"'
    if op == 0x1A:
        return f'{name} "{args[0].decode("ascii", errors="replace")}", {args[1]}, {args[2]}, {args[3]}'
    if op == 0xF0:
        return f"if var[{args[0]}] == {args[1]} goto {args[2]:#06x}"
    if op == 0xF2:
        return f"var[{args[0] & 0x7FFF}] = {operand(args[1])}"
    if 0xF3 <= op <= 0xF7:
        sym = {0xF3: "%", 0xF4: "/", 0xF5: "*", 0xF6: "-", 0xF7: "+"}[op]
        return f"var[{args[0] & 0x7FFF}] = {operand(args[1])} {sym} {operand(args[2])}"
    if op == 0xF9:
        return f"if {operand(args[0])} {COMPARE.get(args[1], '?')} {operand(args[2])} skip next"
    if op in (0xF8, 0xFA):
        return f"{name} {args[0]:#06x}"
    return name + (" " + ", ".join(str(a) for a in args) if args else "")


def disassemble(data):
    """모든 이벤트를 따라가며 디스어셈블한 줄 목록. 도달한 명령만 낸다."""
    offsets, body = load(data)
    seen = {}
    work = [(o, f"event {i}") for i, o in enumerate(offsets)]
    labels = {o: f"event_{i}" for i, o in enumerate(offsets)}
    errors = []
    while work:
        p, origin = work.pop()
        while p < len(body) and p not in seen:
            try:
                q, op, name, args = decode_at(body, p)
            except ScriptError as e:
                errors.append(f"{origin}: {e}")
                break
            seen[p] = (q, format_instruction(op, name, args))
            if op in (0xF0, 0xF8, 0xFA):
                target = args[-1]
                labels.setdefault(target, f"L_{target:04x}")
                work.append((target, origin))
            if op == 0xF9:
                # 조건이 참이면 다음 3바이트(대개 goto)를 건너뛴다. 그 뒤도 도달할 수 있는 코드다.
                labels.setdefault(q + 3, f"L_{q + 3:04x}")
                work.append((q + 3, origin))
            if op in (0xF1, 0xFA, 0x01):
                break
            p = q
    lines = []
    for p in sorted(seen):
        if p in labels:
            lines.append(f"{labels[p]}:")
        lines.append(f"  {p:04x}  {seen[p][1]}")
    return lines, errors
