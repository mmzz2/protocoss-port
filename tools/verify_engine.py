#!/usr/bin/env python3
"""C++ 엔진을 Python 디코더와 원본 레퍼런스에 대조한다.

    python tools/verify_engine.py [--exe work/build/desktop/src/Debug/protocoss-assetcheck.exe]
                                  [--game private/protocoss] [--reference <원본 스크린샷 PNG>]

0. 데이터 없이 도는 자체 검사와, 타이틀에 키 입력을 넣어 메뉴가 골라지는지 확인한다.
1. 맵 전체 렌더를 양쪽에서 대조하고, 마을을 걸으며 스크롤을 확인한다.
   새 게임 흐름을 끝까지 돌려 원본 대화 장면 스크린샷(DosBox/protocos_001.png)과 비교한다.
2. 그림·VIS·한글 글리프를 양쪽에서 디코딩해 CRC32 를 비교한다.
2. 타이틀 장면을 창 없이 돌린 화면을 원본 DOSBox 스크린샷과 픽셀 단위로 비교한다.
   (레퍼런스 기본값: 원본 폴더의 DosBox/protocos_000.png. 없으면 건너뛴다)
3. START.DAT 와 SAVEn.DAT 를 읽어 다시 쓴 바이트가 같은지, 불러온 직후 메뉴에서 저장한 파일이
   게임 시계와 검사 워드 말고는 불러온 파일과 같은지 본다.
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


def check_exe_strings(exe, game):
    """엔진이 실행 파일에서 읽는 문구를 이 판(1996년 판, 2023년 수정판)에서 모두 찾는지 본다."""
    r = subprocess.run([str(exe), "exe-strings", str(game)], capture_output=True, text=True)
    moved = sum(1 for line in r.stdout.splitlines() if "->" in line and line.split()[0] != line.split()[2])
    ok = r.returncode == 0
    print(f"exe strings: {'all found' if ok else 'MISSING'} ({moved} at shifted addresses)")
    return ok


def compare_archive(exe, game):
    """C++ 아카이브 해제 결과가 Python 추출기(tools/fnt_extract.py)와 같은지 본다."""
    import fnt_extract
    out = REPO / "work" / "verify" / "PROTOCOS.cpp.EXE"
    out.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run([str(exe), "exe", str(game), str(out)], capture_output=True, text=True)
    data = find(game, "PROTOCOS.FNT").read_bytes()
    expected = None
    for name, method, start, packed, original in fnt_extract.entries(data):
        if name.upper() == "PROTOCOS.EXE":
            expected = fnt_extract._Decoder(data, start).run(original)
    ok = r.returncode == 0 and out.exists() and expected is not None and out.read_bytes() == expected
    print(f"archive: C++ extraction {'matches' if ok else 'DIFFERS from'} the Python extractor")
    out.unlink(missing_ok=True)
    return ok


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


def load_raw_frame(path):
    b = path.read_bytes()
    px, dac = b[:64000], b[64000:]
    pal = [((dac[k * 3] << 2) | (dac[k * 3] >> 4), (dac[k * 3 + 1] << 2) | (dac[k * 3 + 1] >> 4),
            (dac[k * 3 + 2] << 2) | (dac[k * 3 + 2] >> 4)) for k in range(256)]
    return px, pal


def compare_newgame(exe, game):
    """새 게임 흐름(자동 연출 -> 대화 -> 필드 진입)을 끝까지 돌리고, 그 프레임 중 원본 대화 스크린샷과
    가장 가까운 것을 찾는다. 타일 애니메이션 범위와 팔레트 순환 색(진행 시점에 따라 다름)은 뺀다."""
    import shutil
    import struct
    from PIL import Image
    reference = find(game, "DosBox/protocos_001.png")
    out_dir = REPO / "work" / "verify"
    frames = out_dir / "newgame_frames"
    shutil.rmtree(frames, ignore_errors=True)
    frames.mkdir(parents=True)
    r = subprocess.run([str(exe), "newgame", str(game), str(out_dir / "newgame.ppm"), str(frames)],
                       capture_output=True, text=True)
    print("  " + (r.stdout.strip().splitlines() or ["(no output)"])[-1])
    if r.returncode != 0:
        print("newgame: did not finish")
        return False
    if reference is None:
        print("newgame: finished (no reference screenshot)")
        return True
    raw = Image.open(reference).convert("RGB").tobytes()
    ref = [tuple(raw[i:i + 3]) for i in range(0, len(raw), 3)]
    a = maps.Area(game, 0)
    m = a.map(2)
    _, _, map_px = maps.render(m, a.tileset(m.tileset))
    cycled = set()
    for k in range(2):
        first, last = m.header[0x10 + 3 * k], m.header[0x11 + 3 * k]
        if first:
            cycled.update(range(first, last + 1))
    masked = set()
    for rec in m.exits:  # 타일 애니메이션 범위
        x, y, w, h = struct.unpack_from("<4H", rec, 0)
        masked.update((yy * 320 + xx) for yy in range(y * 8, (y + h) * 8) for xx in range(x * 8, (x + w) * 8))
    masked.update(i for i in range(64000) if map_px[i] in cycled)
    best = None
    for f in sorted(frames.glob("*.raw")):
        px, pal = load_raw_frame(f)
        d = sum(1 for i in range(0, 64000, 7) if pal[px[i]] != ref[i])
        if best is None or d < best[0]:
            best = (d, f)
    px, pal = load_raw_frame(best[1])
    count = sum(1 for i in range(64000) if i not in masked and pal[px[i]] != ref[i])
    shutil.rmtree(frames, ignore_errors=True)
    print(f"newgame: best frame vs {reference.name}: {count} differing pixel(s) outside animated tiles")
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


def check_saves(exe, game):
    """원본 세이브를 읽고 다시 쓴 바이트가 같은지 (검사 워드는 원본 값)."""
    r = subprocess.run([str(exe), "saves", str(game)], capture_output=True, text=True)
    print(r.stdout.strip().splitlines()[-1] if r.stdout.strip() else "saves: no output")
    return r.returncode == 0


def check_menu_save(exe, game):
    """SAVE0 을 불러와 곧바로 메뉴의 저장 칸 4번에 저장한다. 바뀌어도 되는 곳은 게임 시계(+0x50~+0x5B)와
    끝의 검사 워드뿐이다. 화면은 work/verify/menu/ 에 남긴다."""
    original = find(game, "DATA/SAVE0.DAT")
    if original is None:
        print("menu save: no SAVE0.DAT, skipped")
        return True
    out_dir = REPO / "work" / "verify" / "menu"
    save_dir = REPO / "work" / "verify" / "menu-saves"
    out_dir.mkdir(parents=True, exist_ok=True)
    save_dir.mkdir(parents=True, exist_ok=True)
    written = save_dir / "save3.dat"
    if written.exists():
        written.unlink()
    # 지역 이름 -> 메뉴 열기 -> 커서(3)를 저장(0)으로 -> 4번 칸 -> 저장 -> 닫기
    keys = "w400,a,w200,enter,w200,up,up,up,w40,s,enter,w100,down,down,down,w30,s,enter,w100,s,esc,w200,esc,w200,s"
    r = subprocess.run([str(exe), "menu", str(game), "0", str(out_dir), str(save_dir), keys],
                       capture_output=True, text=True)
    if r.returncode != 0 or not written.exists():
        print("menu save: FAILED (no file written)")
        return False
    a, b = original.read_bytes(), written.read_bytes()
    allowed = set(range(0x50, 0x5C)) | {len(a) - 2, len(a) - 1}
    bad = [i for i in range(min(len(a), len(b))) if a[i] != b[i] and i not in allowed]
    same = len(a) == len(b) and not bad
    print(f"menu save: {len(b)} bytes, " + ("same apart from clock and check word" if same
                                             else f"DIFFERENT at {[hex(i) for i in bad[:8]]}"))
    return same


def check_shop(exe, game):
    """SAVE0 에서 아이템 상점 3번을 열어 콘디션(아이템 5, 70) 12개를 사고, 메뉴로 칸 4번에 저장한다.
    돈 1770 -> 930, 아이템 5 의 개수 0 -> 12 여야 한다. 화면은 work/verify/shop/ 에 남긴다."""
    if find(game, "DATA/SAVE0.DAT") is None:
        print("shop: no SAVE0.DAT, skipped")
        return True
    out_dir = REPO / "work" / "verify" / "shop"
    save_dir = REPO / "work" / "verify" / "shop-saves"
    out_dir.mkdir(parents=True, exist_ok=True)
    save_dir.mkdir(parents=True, exist_ok=True)
    written = save_dir / "save3.dat"
    if written.exists():
        written.unlink()
    # 지역 이름 -> 사기 -> 세 번째 물건 -> 2개 -> 위로 +10 -> 사기 -> 나가기 -> 메뉴에서 4번 칸에 저장
    keys = ("@shop3.0,w100,enter,w60,enter,w30,right,right,w20,enter,w30,right,w10,up,w10,s,enter,w60,s,"
            "esc,w20,esc,w60,enter,w200,up,up,up,w40,enter,w100,down,down,down,w30,enter,w100,esc,w200,esc,w200,s")
    r = subprocess.run([str(exe), "menu", str(game), "0", str(out_dir), str(save_dir), keys],
                       capture_output=True, text=True)
    if r.returncode != 0 or not written.exists():
        print("shop: FAILED (no file written)")
        return False
    b = written.read_bytes()
    money = int.from_bytes(b[0x77:0x7B], "little")
    count = b[0x7B + 5]
    ok = money == 930 and count == 12
    print(f"shop: money {money}, item 5 x {count} " + ("(as expected)" if ok else "(expected 930, 12)"))
    return ok


def check_battle(exe, game):
    """SAVE0 에서 몬스터 무리 1번(그리폰 하나)과 싸워 이기고, 메뉴로 칸 4번에 저장한다.
    경험치 30 의 두 배인 60 이 돈에 더해져 1770 -> 1830 이어야 한다. 화면은 work/verify/battle/ 에 남긴다."""
    if find(game, "DATA/SAVE0.DAT") is None:
        print("battle: no SAVE0.DAT, skipped")
        return True
    out_dir = REPO / "work" / "verify" / "battle"
    save_dir = REPO / "work" / "verify" / "battle-saves"
    out_dir.mkdir(parents=True, exist_ok=True)
    save_dir.mkdir(parents=True, exist_ok=True)
    written = save_dir / "save3.dat"
    if written.exists():
        written.unlink()
    # 지역 이름 -> 공격 -> 고르기 -> 이긴 뒤 필드 -> 메뉴에서 4번 칸에 저장
    keys = ("@battle1,w100,enter,w150,up,w40,s,enter,w20,s,w60,s,w400,s,"
            "enter,w200,up,up,up,w40,enter,w100,down,down,down,w30,enter,w100,esc,w200,esc,w200,s")
    r = subprocess.run([str(exe), "menu", str(game), "0", str(out_dir), str(save_dir), keys],
                       capture_output=True, text=True)
    if r.returncode != 0 or "battle 1 won" not in r.stdout or not written.exists():
        print("battle: FAILED (" + (r.stdout.strip().splitlines() or ["no output"])[-1] + ")")
        return False
    money = int.from_bytes(written.read_bytes()[0x77:0x7B], "little")
    ok = money == 1830
    print(f"battle: won, money {money} " + ("(as expected)" if ok else "(expected 1830)"))
    return ok


def check_music(exe, game):
    """S&W/*.MFA 를 모두 OPL2 로 3초씩 연주해 읽기와 소리를 확인한다. WAV 는 work/verify/music/ 에 남긴다."""
    songs = sorted(p.name for p in (game / "S&W").glob("*.MFA")) if (game / "S&W").is_dir() else []
    if not songs:
        print("music: no S&W/*.MFA, skipped")
        return True
    out_dir = REPO / "work" / "verify" / "music"
    out_dir.mkdir(parents=True, exist_ok=True)
    silent = []
    for name in songs:
        r = subprocess.run([str(exe), "music", str(game), name, str(out_dir / (name[:-4] + ".wav")), "3"],
                           capture_output=True, text=True)
        peak = int(r.stdout.rsplit("peak", 1)[-1]) if r.returncode == 0 and "peak" in r.stdout else 0
        if peak == 0:
            silent.append(name)
    ok = not silent
    print(f"music: {len(songs)} songs" + (", all play" if ok else f", silent or broken: {' '.join(silent)}"))
    return ok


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
    for cmd in (["selftest"], ["gamepad"], ["title-input", str(args.game)]):
        r = subprocess.run([str(args.exe), *cmd], capture_output=True, text=True)
        print(r.stdout.strip())
        ok = ok and r.returncode == 0
    ok = compare_decoders(args.exe, args.game) and ok
    ok = compare_archive(args.exe, args.game) and ok
    ok = check_exe_strings(args.exe, args.game) and ok
    ok = compare_maps(args.exe, args.game) and ok
    ok = compare_newgame(args.exe, args.game) and ok
    ok = check_walk(args.exe, args.game) and ok
    ok = compare_title(args.exe, args.game, reference) and ok
    ok = check_saves(args.exe, args.game) and ok
    ok = check_menu_save(args.exe, args.game) and ok
    ok = check_shop(args.exe, args.game) and ok
    ok = check_music(args.exe, args.game) and ok
    ok = check_battle(args.exe, args.game) and ok
    print("OK" if ok else "FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
