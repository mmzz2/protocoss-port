#!/usr/bin/env python3
"""모든 지역의 모든 사건을 인자마다 한 번씩 엔진으로 돌려 오류를 찾는다.

사건 머리의 "if var[1] == N goto" 표에서 인자 목록을 읽고, 사건마다 시작할 맵을 고른다(제자리 자동 연출이면
그 AUTOANI 의 맵, 아니면 그 지역 스크립트가 가장 자주 가는 맵). 실행은 protocoss-assetcheck sweep 이 한다.
새 게임 상태(START.DAT)에서 아무 사건이나 돌리므로 GAMEOVER, LIMIT(상점, 길이 막힌 걷기 등), HALT(원본도
멈추는 상태 오류)는 생길 수 있다. ERROR 만 엔진 쪽 문제로 본다.

    python tools/sweep_events.py [--exe EXE] [--game DIR] [--out DIR]

출력(목록, 결과, 멈춘 화면)은 원본에서 나온 것이므로 work/ 아래에 둔다.
"""
import argparse
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from protocoss import script  # noqa: E402


def events(game):
    """(지역, 사건, 인자, 맵) 목록."""
    out = []
    for area in range(6):
        path = game / "DATA" / f"AREA{area:02d}.G&M"
        if not path.exists():
            continue
        data = path.read_bytes()
        offsets, body = script.load(data)
        lines, _ = script.disassemble(data)
        maps = Counter()
        for line in lines:
            parts = line.split()
            if len(parts) >= 3 and parts[1] in ("op02", "enter_field"):
                maps[int(parts[2].rstrip(","))] += 1
        home = maps.most_common(1)[0][0] if maps else 0
        for event, start in enumerate(offsets):
            targets = {}
            p = start
            while True:
                q, op, _, args = script.decode_at(body, p)
                if op != 0xF0 or args[0] != 1:
                    break
                targets[args[1]] = args[2]
                p = q
            if not targets:
                targets = {0: start}
            for param, p in targets.items():
                out.append((area, event, param, start_map(game, body, p, home)))
    return out


def start_map(game, body, p, home):
    """제자리 자동 연출(op00 n, 0)이면 그 AUTOANI 의 맵. 맵을 옮기거나 끝나면 기본 맵."""
    for _ in range(200):
        try:
            q, op, _, args = script.decode_at(body, p)
        except script.ScriptError:
            break
        if op == 0x00:
            anim = game / "DATA" / f"AUTOANI.{args[0]:03d}"
            if args[1] == 0 and anim.exists():
                return struct.unpack_from("<i", anim.read_bytes(), 4)[0]
            break
        if op in (0x01, 0x02, 0x16, 0xF1, 0xFA):
            break
        p = q
    return home


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", type=Path, default=REPO / "work/build/desktop/src/Debug/protocoss-assetcheck.exe")
    ap.add_argument("--game", type=Path, default=REPO / "private" / "protocoss")
    ap.add_argument("--out", type=Path, default=REPO / "work" / "verify" / "sweep")
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    listing = args.out / "events.txt"
    listing.write_text("".join(f"{a} {e} {p} {m}\n" for a, e, p, m in events(args.game)))
    r = subprocess.run([str(args.exe), "sweep", str(args.game), str(listing), str(args.out)],
                       capture_output=True, text=True)
    (args.out / "result.txt").write_text(r.stdout)
    kinds = Counter(line.split(": ", 1)[1].split()[0] for line in r.stdout.splitlines() if " map " in line)
    print("sweep:", ", ".join(f"{k} {v}" for k, v in sorted(kinds.items())))
    for line in r.stdout.splitlines():
        if ": ERROR" in line:
            print(" ", line)
    return 0 if kinds.get("ERROR", 0) == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
