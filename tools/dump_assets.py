#!/usr/bin/env python3
"""원본 데이터를 PNG/JSON 으로 내보내 포맷 해독 결과를 눈으로 확인한다.

    python tools/dump_assets.py [--game private/protocoss] [--out work/extracted/assets] [--only vis,sprites,...]

출력은 원본에서 나온 것이므로 work/ 아래에만 둔다 (공개 저장소에 넣지 않는다).
  vis/      VIS 마다 프레임 견본 시트 (--vis-all 이면 모든 프레임)
  sprites/  SPR/IMG 묶음마다 시트
  fonts/    한글 자모 글리프 시트, ASCII 시트
  tables/   LST, GUP 의 JSON
요약 끝에 디코딩 실패와 손상 목록을 낸다. 하나라도 실패하면 종료 코드 1.
"""
import argparse
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

from PIL import Image  # noqa: E402

from protocoss import font, palette, sprite, tables, vis  # noqa: E402

PROBLEMS = []


def find(root, rel):
    """대소문자를 가리지 않고 파일을 찾는다."""
    p = root
    for part in rel.split("/"):
        matches = [c for c in p.iterdir() if c.name.upper() == part.upper()] if p.is_dir() else []
        if not matches:
            return None
        p = matches[0]
    return p


def sheet(images, cols, background=(32, 32, 48, 255), gap=2):
    if not images:
        return None
    cw = max(im.width for im in images) + gap
    ch = max(im.height for im in images) + gap
    rows = (len(images) + cols - 1) // cols
    out = Image.new("RGBA", (cw * min(cols, len(images)), ch * rows), background)
    for i, im in enumerate(images):
        out.alpha_composite(im.convert("RGBA"), ((i % cols) * cw, (i // cols) * ch))
    return out


def dump_vis(game, out, all_frames):
    d = out / "vis"
    d.mkdir(parents=True, exist_ok=True)
    grp = find(game, "GRP")
    for path in sorted(grp.glob("*.[Vv][Ii][Ss]")):
        data = path.read_bytes()
        try:
            v = vis.Vis(data)
        except vis.VisError as e:
            try:
                w, h, px, rgb = vis.decode_panorama(data)
            except vis.VisError:
                PROBLEMS.append(f"{path.name}: {e}")
                continue
            im = Image.frombytes("P", (w, h), px)
            im.putpalette(palette.flat(rgb))
            im.save(d / f"{path.stem}.png")
            continue
        pal = palette.flat(v.palette)
        step = 1 if all_frames else max(1, v.frame_count // 16)
        frames = []
        for i, fr in enumerate(v.frames()):
            if i % step:
                continue
            im = Image.frombytes("P", (vis.WIDTH, vis.HEIGHT), fr)
            im.putpalette(pal)
            if all_frames:
                im.save(d / f"{path.stem}_{i:04d}.png")
            else:
                frames.append(im)
        if frames:
            sheet([f.resize((160, 100)) for f in frames], 4).save(d / f"{path.stem}.png")
        if v.truncated:
            PROBLEMS.append(f"{path.name}: last frame data is truncated (damaged file?)")
    print("vis: done")


def dump_sprites(game, out):
    d = out / "sprites"
    d.mkdir(parents=True, exist_ok=True)
    pal = palette.load(find(game, "DATA/PROTOCOS.PAL"))

    def decode_all(name, data, ranges, headered):
        images = []
        for i, (a, b) in enumerate(ranges):
            if a == b:
                continue
            try:
                sp, end = sprite.decode(data, a, b, headered)
                if b - end >= 4:
                    PROBLEMS.append(f"{name}[{i}]: {b - end} bytes left after picture")
                images.append(sp.to_image(pal))
            except sprite.SpriteError as e:
                PROBLEMS.append(f"{name}[{i}]: {e}")
        return images

    banks = [  # (파일, 묶음 종류, 머리 유무, 시트 열 수)
        ("GRP/COMMON.IMG", "counted", False, 12), ("GRP/IMENU.IMG", "counted", False, 12),
        ("GRP/STATMENU.IMG", "counted", False, 6), ("GRP/SLEEP.IMG", "counted", False, 8),
        ("GRP/PRESS.IMG", "set", False, 12), ("GRP/TIMETL.IMG", "single", True, 1),
        ("GRP/MONSTER.SPR", "counted", True, 8), ("GRP/EFFECT.SPR", "counted", True, 16),
        ("GRP/BAT-MENU.SPR", "counted", True, 16), ("GRP/SMALL.SPR", "counted", True, 11),
        ("GRP/EXTRA.SPR", "set", False, 12),
    ]
    for rel, kind, headered, cols in banks:
        path = find(game, rel)
        if path is None:
            PROBLEMS.append(f"{rel}: missing")
            continue
        data = path.read_bytes()
        ranges = {"counted": sprite.counted_bank, "set": sprite.frame_set, "single": sprite.single}[kind](data)
        images = decode_all(path.name, data, ranges, headered)
        sh = sheet(images, cols)
        if sh:
            sh.save(d / f"{path.stem}.png")
    user = find(game, "GRP/USER.SPR").read_bytes()
    for n, ranges in enumerate(sprite.user_bank(user)):
        sh = sheet(decode_all(f"USER.SPR#{n}", user, ranges, True), 12)
        if sh:
            sh.save(d / f"USER_{n:02d}.png")
    sda = find(game, "GRP/PEOPLE.SDA").read_bytes()
    spr = find(game, "GRP/PEOPLE.SPR").read_bytes()
    people = sprite.indexed_bank(sda, spr)
    for start in range(0, len(people), 32):
        images = []
        for n, ranges in enumerate(people[start:start + 32]):
            images += decode_all(f"PEOPLE#{start + n}", spr, ranges, False)
        sh = sheet(images, 24)
        if sh:
            sh.save(d / f"PEOPLE_{start:03d}.png")
    print("sprites: done")


def dump_fonts(game, out):
    d = out / "fonts"
    d.mkdir(parents=True, exist_ok=True)
    f = font.Font.load(game)

    def glyph_image(data, w):
        im = Image.new("L", (w, 16), 0)
        px = im.load()
        stride = w // 8
        for y in range(16):
            for x in range(w):
                if data[y * stride + x // 8] & (0x80 >> (x % 8)):
                    px[x, y] = 255
        return im

    for part, count in (("cho", font.CHO_BULS * font.CHO_GLYPHS), ("jung", font.JUNG_BULS * font.JUNG_GLYPHS),
                        ("jong", font.JONG_BULS * font.JONG_GLYPHS)):
        table = getattr(f, part)
        per_row = {"cho": font.CHO_GLYPHS, "jung": font.JUNG_GLYPHS, "jong": font.JONG_GLYPHS}[part]
        images = [glyph_image(table[i * 32:(i + 1) * 32], 16) for i in range(count)]
        sheet(images, per_row, background=(0, 0, 0, 255)).save(d / f"hangul_{part}.png")
    sheet([glyph_image(f.ascii_glyph(c), 8) for c in range(256)], 32,
          background=(0, 0, 0, 255)).save(d / "english.png")
    print("fonts: done")


def dump_tables(game, out):
    d = out / "tables"
    d.mkdir(parents=True, exist_ok=True)
    for name in tables.LST_SCHEMAS:
        path = find(game, f"ORIData/{name}") or find(game, f"DATA/{name}")
        if path is None:
            PROBLEMS.append(f"{name}: missing")
            continue
        data = path.read_bytes()
        try:
            records = tables.read_mon_grp(data) if name == "MON_GRP.LST" else tables.read_lst(name, data)
        except ValueError as e:
            PROBLEMS.append(str(e))
            continue
        (d / f"{path.stem}.json").write_text(json.dumps(records, ensure_ascii=False, indent=1), encoding="utf-8")
    for name in ("ITEM_P.GUP", "WEAPON_P.GUP", "MAGICSHO.GUP", "HOTEL.GUP", "MAP_NAME.GUP"):
        path = find(game, f"DATA/{name}")
        if path is None:
            PROBLEMS.append(f"{name}: missing")
            continue
        blobs = tables.read_gup(path.read_bytes())
        if name == "MAP_NAME.GUP":
            content = [[tables.decode_text(b[i:i + 30]) for i in range(0, len(b), 30)] for b in blobs]
        else:
            content = [b.hex(" ") for b in blobs]
        (d / f"{path.stem}.json").write_text(json.dumps(content, ensure_ascii=False, indent=1), encoding="utf-8")
    print("tables: done")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=Path, default=REPO / "private" / "protocoss")
    ap.add_argument("--out", type=Path, default=REPO / "work" / "extracted" / "assets")
    ap.add_argument("--only", default="vis,sprites,fonts,tables")
    ap.add_argument("--vis-all", action="store_true", help="VIS 의 모든 프레임을 낱장 PNG로")
    args = ap.parse_args()
    if not args.game.is_dir():
        sys.exit(f"원본 게임 폴더가 없습니다: {args.game} (docs/BUILD.md)")
    jobs = {"vis": lambda: dump_vis(args.game, args.out, args.vis_all),
            "sprites": lambda: dump_sprites(args.game, args.out),
            "fonts": lambda: dump_fonts(args.game, args.out),
            "tables": lambda: dump_tables(args.game, args.out)}
    for name in args.only.split(","):
        jobs[name.strip()]()
    print(f"\n{len(PROBLEMS)} problem(s)")
    for p in PROBLEMS:
        print("  " + p)
    sys.exit(1 if PROBLEMS else 0)


if __name__ == "__main__":
    main()
