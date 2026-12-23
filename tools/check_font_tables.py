#!/usr/bin/env python3
"""tools/protocoss/font.py 의 한글 조합 규칙이 원본 실행 파일의 표와 같은지 확인한다.

    python tools/check_font_tables.py [work/extracted/PROTOCOS.flat.bin]

원본 표의 위치는 한글 출력 함수(PROTOCOS.EXE 0x00014108)에서 확인했다.
조합형 상위·하위 바이트의 가능한 모든 조합에서 자모 번호와 벌 선택을 비교한다.
"""
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
from protocoss import font  # noqa: E402

BASE = 0x10000
TABLES = {  # 이름: (주소, 길이)
    "cho_index": (0x14040, 31), "jung_index": (0x1405F, 31), "jong_index": (0x1407E, 31),
    "jung_bul_nojong": (0x1409D, 20), "jung_bul_jong": (0x140B1, 20), "jong_bul": (0x140C5, 22),
    "cho_bul_nojong": (0x140DB, 22), "cho_bul_jong": (0x140F1, 22),
}


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else REPO / "work" / "extracted" / "PROTOCOS.flat.bin"
    img = path.read_bytes()
    t = {k: img[a - BASE:a - BASE + n] for k, (a, n) in TABLES.items()}
    mismatches = 0
    for v in range(32):
        checks = [("cho", t["cho_index"], font._cho_index), ("jung", t["jung_index"], font._jung_index),
                  ("jong", t["jong_index"], font._jong_index)]
        for name, table, fn in checks:
            if v < 31 and table[v] != fn(v):
                print(f"{name} index {v}: original {table[v]} mine {fn(v)}")
                mismatches += 1
    for cho in range(20):
        for has_jong in (False, True):
            orig = t["jung_bul_jong" if has_jong else "jung_bul_nojong"][cho]
            if orig != font.jung_bul(cho, has_jong):
                print(f"jung_bul cho={cho} jong={has_jong}: original {orig} mine {font.jung_bul(cho, has_jong)}")
                mismatches += 1
    for jung in range(22):
        for has_jong in (False, True):
            orig = t["cho_bul_jong" if has_jong else "cho_bul_nojong"][jung]
            if orig != font.cho_bul(jung, has_jong):
                print(f"cho_bul jung={jung} jong={has_jong}: original {orig} mine {font.cho_bul(jung, has_jong)}")
                mismatches += 1
        if t["jong_bul"][jung] != font.jong_bul(jung):
            print(f"jong_bul jung={jung}: original {t['jong_bul'][jung]} mine {font.jong_bul(jung)}")
            mismatches += 1
    print("OK: rules match the original tables" if mismatches == 0 else f"{mismatches} mismatches")
    sys.exit(1 if mismatches else 0)


if __name__ == "__main__":
    main()
