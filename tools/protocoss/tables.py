"""데이터 표 LST, GUP (docs/formats/tables.md).

LST 는 고정 크기 레코드의 배열이다. 문자열은 조합형이고 NUL 로 끝난다.
숫자 필드의 의미는 아직 다 밝히지 못했으므로, 알려진 문자열 필드를 뺀 나머지는
레코드 안의 오프셋을 열쇠로 한 원시 바이트(16진)로 낸다.
"""
import struct

# 파일 이름: (레코드 크기, {필드 이름: (오프셋, 길이)})
LST_SCHEMAS = {
    "ITEM.LST": (58, {"name": (0x00, 21), "description": (0x1C, 30)}),
    "WEAPON.LST": (84, {"name": (0x00, 21), "description": (0x36, 30)}),
    "MAGIC.LST": (89, {"name": (0x00, 21), "description": (0x1D, 60)}),
    "MON_PARA.LST": (89, {"internal_name": (0x00, 21)}),
    "SB_PARA.LST": (46, {"owner": (0x01, 21), "skill": (0x16, 14)}),
    "MON_GRP.LST": (32, {}),
    "LEV_PARA.LST": (20, {}),
}


def decode_text(raw):
    """NUL 앞까지를 조합형으로 해석한다."""
    raw = raw.split(b"\0", 1)[0]
    return raw.decode("johab", errors="replace")


def read_lst(name, data):
    size, fields = LST_SCHEMAS[name.upper()]
    if len(data) % size:
        raise ValueError(f"{name}: size {len(data)} is not a multiple of record size {size}")
    records = []
    for i in range(len(data) // size):
        rec = data[i * size:(i + 1) * size]
        out = {"index": i}
        covered = set()
        for key, (off, length) in fields.items():
            out[key] = decode_text(rec[off:off + length])
            covered.update(range(off, off + length))
        raw = {}
        run_start = None
        for o in range(size + 1):
            inside = o < size and o not in covered
            if inside and run_start is None:
                run_start = o
            elif not inside and run_start is not None:
                chunk = rec[run_start:o]
                if any(chunk):
                    raw[f"{run_start:#04x}"] = chunk.hex(" ")
                run_start = None
        out["raw"] = raw
        records.append(out)
    return records


def read_mon_grp(data):
    """MON_GRP.LST: 출현 그룹. 몬스터 5칸의 x, y 와 몬스터 번호(1부터, 0은 빈칸)."""
    groups = []
    for i in range(len(data) // 32):
        xs = struct.unpack_from("<5h", data, i * 32)
        ys = struct.unpack_from("<5h", data, i * 32 + 10)
        ids = struct.unpack_from("<5h", data, i * 32 + 20)
        slots = [{"monster": m - 1, "x": x, "y": y} for x, y, m in zip(xs, ys, ids) if m]
        groups.append({"index": i, "slots": slots, "byte_1e": data[i * 32 + 0x1E],
                       "byte_1f": data[i * 32 + 0x1F]})
    return groups


def read_gup(data):
    """GUP: (u32 오프셋, u32 크기) 색인 뒤에 덩어리. 색인 개수는 첫 오프셋 / 8."""
    first = struct.unpack_from("<I", data, 0)[0]
    blobs = []
    for i in range(first // 8):
        off, size = struct.unpack_from("<II", data, i * 8)
        blobs.append(data[off:off + size])
    return blobs
