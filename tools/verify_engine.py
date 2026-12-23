#!/usr/bin/env python3
"""C++ 엔진을 Python 디코더와 원본 레퍼런스에 대조한다.

    python tools/verify_engine.py [--exe work/build/desktop/src/Debug/protocoss-assetcheck.exe]
                                  [--game private/protocoss] [--reference <원본 스크린샷 PNG>]

0. 데이터 없이 도는 자체 검사와, 타이틀에 키 입력을 넣어 메뉴가 골라지는지 확인한다.
1. 맵 전체 렌더를 양쪽에서 대조하고, 새 게임 첫 필드 화면을 확인하고, 마을을 걸으며 스크롤을 확인한다.
2. 그림·VIS·한글 글리프를 양쪽에서 디코딩해 CRC32 를 비교한다.
2. 타이틀 장면을 창 없이 돌린 화면을 원본 DOSBox 스크린샷과 픽셀 단위로 비교한다.
   (레퍼런스 기본값: 원본 폴더의 DosBox/protocos_000.png. 없으면 건너뛴다)
원본 데이터가 필요하다. 출력 이미지는 work/verify/ 에 쓴다.
"""
import argparse
import subprocess
import sys
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

from protocoss import font, maps, palette, sprite, vis  # noqa: E402

BANKS = {  # C++ assetcheck 의 kBanks 와 같은 목록
    "GRP/COMMON.IMG": ("counted", False), "GRP/IMENU.IMG": ("counted", False),
    "GRP/STATMENU.IMG": ("counted", False), "GRP/SLEEP.IMG": ("counted", False),
    "GRP/PRESS.IMG": ("set", False), "GRP/TIMETL.IMG": ("single", True),
    "GRP/MONSTER.SPR": ("counted", True), "GRP/EFFECT.SPR": ("counted", True),
    "GRP/BAT-MENU.SPR": ("counted", True), "GRP/SMALL.SPR": ("counted", True),
    "GRP/EXTRA.SPR": ("set", False),
}
VIS_FILES = ["GRP/OPEN.VIS", "GRP/PRO2.VIS", "GRP/PRO6.VIS", "GRP/38.VIS",
             "GRP/64A.VIS", "GRP/MEDIL05.VIS", "GRP/SSTAR5.VIS", "GRP/#2.VIS"]


def find(root, rel):
    p = root
    for part in rel.split("/"):
        matches = [c for c in p.iterdir() if c.name.upper() == part.upper()]
        if not matches:
            return None
        p = matches[0]
    return p


def bitmap_crc(sp):
    buf = bytearray([sp.width & 0xFF, sp.width >> 8, sp.height & 0xFF, sp.height >> 8])
    buf += bytes(0 if c == sprite.TRANSPARENT else c for c in sp.pixels)
    buf += bytes(0 if c == sprite.TRANSPARENT else 1 for c in sp.pixels)
    return zlib.crc32(buf)


def python_lines(game):
    lines = []
    for rel, (kind, headered) in BANKS.items():
        data = find(game, rel).read_bytes()
        ranges = {"counted": sprite.counted_bank, "set": sprite.frame_set, "single": sprite.single}[kind](data)
        for i, (a, b) in enumerate(ranges):
            if a == b:
                continue
            sp, _ = sprite.decode(data, a, b, headered)
            lines.append(f"IMG {rel} {i} {bitmap_crc(sp):08x}")
    for rel in VIS_FILES:
        v = vis.Vis(find(game, rel).read_bytes())
        crc, n = 0, 0
        for fr in v.frames():
            crc = zlib.crc32(fr, crc)
            n += 1
        lines.append(f"VIS {rel} {n} {crc:08x}" + (" truncated" if v.truncated else ""))
    f = font.Font.load(game)
    crc = 0
    for hi in range(0x88, 0xD4):
        for lo in range(0x41, 0xFF):
            if 0x7E < lo < 0x81:
                continue
            crc = zlib.crc32(f.hangul_glyph(hi, lo), crc)
    lines.append(f"FONT hangul {crc:08x}")
    return lines


def compare_decoders(exe, game):
    out = subprocess.run([str(exe), "crc", str(game)], capture_output=True, text=True, check=True).stdout
    cpp = [l for l in out.splitlines() if l.strip()]
    py = python_lines(game)
    mismatches = [(a, b) for a, b in zip(cpp, py) if a != b]
    if len(cpp) != len(py):
        print(f"decoders: line count differs (C++ {len(cpp)}, Python {len(py)})")
        return False
    for a, b in mismatches[:20]:
        print(f"  C++    {a}\n  Python {b}")
    print(f"decoders: {len(cpp)} items, {len(mismatches)} mismatch(es)")
    return not mismatches


def compare_maps(exe, game):
    out = subprocess.run([str(exe), "maps", str(game)], capture_output=True, text=True, check=True).stdout
    cpp = set(l for l in out.splitlines() if l.startswith("MAP"))
    total = mismatches = 0
    for area in range(6):
        a = maps.Area(game, area)
        for i in range(len(a.map_offsets)):
            m = a.map(i)
            _, _, px = maps.render(m, a.tileset(m.tileset))
            total += 1
            if f"MAP {area} {i} {zlib.crc32(px):08x}" not in cpp:
                mismatches += 1
    print(f"maps: {total} maps, {mismatches} mismatch(es)")
    return mismatches == 0 and len(cpp) == total


def compare_newgame(exe, game):
    """새 게임 첫 화면 = 지역 0 맵 2, 스크롤 (0, 0), 팔레트 63/64 (필드 진입 0x0001F188 의 마지막 단계).

    스프라이트(주인공과 인물), 팔레트 순환 색, 타일 애니메이션 범위는 맵 렌더와 다르므로 빼고 비교한다.
    """
    import struct
    from PIL import Image
    out_dir = REPO / "work" / "verify"
    out_dir.mkdir(parents=True, exist_ok=True)
    ppm = out_dir / "newgame.ppm"
    subprocess.run([str(exe), "newgame", str(game), str(ppm)], check=True, capture_output=True)
    got = Image.open(ppm).convert("RGB")
    got.save(out_dir / "newgame.png")
    a = maps.Area(game, 0)
    m = a.map(2)
    _, _, px = maps.render(m, a.tileset(m.tileset))
    off = a.tileset_offsets[m.tileset]
    pal = palette.vga6_to_rgb(bytes(v * 63 // 64 for v in a.soc[off + 2:off + 2 + 768]))
    cycled = set()
    for k in range(2):
        first, last = m.header[0x10 + 3 * k], m.header[0x11 + 3 * k]
        if first:
            cycled.update(range(first, last + 1))
    boxes = [(96 - 16, 56 - 16, 32, 48)]  # 주인공 (스크립트의 필드 진입 인자)
    for p in m.people:
        boxes.append((*struct.unpack_from("<2i", p, 4), 32, 48))
    for rec in m.exits:  # 타일 애니메이션 범위 (칸 단위 x, y, 폭, 높이)
        x, y, w, h = struct.unpack_from("<4H", rec, 0)
        boxes.append((x * 8, y * 8, w * 8, h * 8))
    got_px = got.load()
    count = 0
    for y in range(200):
        for x in range(320):
            if px[y * 320 + x] in cycled or any(bx <= x < bx + bw and by <= y < by + bh for bx, by, bw, bh in boxes):
                continue
            if got_px[x, y] != pal[px[y * 320 + x]]:
                count += 1
    print(f"newgame: {count} differing pixel(s) outside sprites and animations")
    return count == 0


def check_walk(exe, game):
    """마을(지역 0 맵 4)을 걸으며, 조금씩 스크롤해 온 배경이 처음부터 다시 그린 배경과 같은지 본다."""
    r = subprocess.run([str(exe), "walk", str(game), "0", "4"], capture_output=True, text=True)
    legs = [l for l in r.stdout.splitlines() if l.startswith("WALK")]
    for l in legs:
        print("  " + l)
    print(f"walk: {len(legs)} legs, " + ("all match" if r.returncode == 0 else "MISMATCH"))
    return r.returncode == 0 and len(legs) > 0


def compare_title(exe, game, reference):
    from PIL import Image, ImageChops
    out_dir = REPO / "work" / "verify"
    out_dir.mkdir(parents=True, exist_ok=True)
    ppm = out_dir / "title.ppm"
    subprocess.run([str(exe), "title", str(game), str(ppm), "300"], check=True, capture_output=True)
    mine = Image.open(ppm).convert("RGB")
    mine.save(out_dir / "title.png")
    if reference is None or not reference.exists():
        print("title: no reference screenshot, skipped (rendered work/verify/title.png)")
        return True
    ref = Image.open(reference).convert("RGB")
    diff = ImageChops.difference(mine, ref)
    bbox = diff.getbbox()
    raw = diff.tobytes()
    count = sum(1 for i in range(0, len(raw), 3) if raw[i:i + 3] != b"\0\0\0")
    if count:
        diff.point(lambda v: 255 if v else 0).save(out_dir / "title_diff.png")
    print(f"title: {count} differing pixel(s) vs {reference.name}" + (f", box {bbox}" if bbox else ""))
    return count == 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", type=Path,
                    default=REPO / "work" / "build" / "desktop" / "src" / "Debug" / "protocoss-assetcheck.exe")
    ap.add_argument("--game", type=Path, default=REPO / "private" / "protocoss")
    ap.add_argument("--reference", type=Path, default=None)
    args = ap.parse_args()
    if not args.game.is_dir():
        sys.exit(f"원본 게임 폴더가 없습니다: {args.game}")
    reference = args.reference or find(args.game, "DosBox/protocos_000.png")
    ok = True
    for cmd in (["selftest"], ["title-input", str(args.game)]):
        r = subprocess.run([str(args.exe), *cmd], capture_output=True, text=True)
        print(r.stdout.strip())
        ok = ok and r.returncode == 0
    ok = compare_decoders(args.exe, args.game) and ok
    ok = compare_maps(args.exe, args.game) and ok
    ok = compare_newgame(args.exe, args.game) and ok
    ok = check_walk(args.exe, args.game) and ok
    ok = compare_title(args.exe, args.game, reference) and ok
    print("OK" if ok else "FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
