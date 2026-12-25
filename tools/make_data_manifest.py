#!/usr/bin/env python3
"""공개판이 가져온 원본 데이터를 대조할 해시 목록 data/manifest.json 을 만든다.

목록에는 파일 이름, 크기, SHA-256 만 담는다 (원본 내용은 담지 않는다. docs/02-porting-plan.md 3.4절).
대상은 앱이 가져오는 파일과 같다: DATA, GRP, MAP, S&W 폴더, HANGUL.FNT, ENGLISH.FNT, PROTOCOS.FNT, ENDING.EXE.
ORIData/*.LST 가 있으면 수정되지 않은 원본으로 보고 DATA/ 의 같은 이름 대신 쓴다. 세이브(DATA/SAVE*.DAT)는 뺀다.

판본이 여럿이면 --also 로 다른 판의 폴더를 더 준다. 기준 판과 내용이 다른 파일은 "alternates" 에
그 판의 크기와 해시를 더한다 (예: 2023년 수정판의 PROTOCOS.FNT). 기준 판에 없는 파일은 넣지 않는다.

사용법: python tools/make_data_manifest.py [--game private/protocoss] [--also <다른 판 폴더> ...]
                                         [--out data/manifest.json]
"""
import argparse
import hashlib
import json
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
FOLDERS = ("DATA", "GRP", "MAP", "S&W")
ROOT_FILES = ("HANGUL.FNT", "ENGLISH.FNT", "PROTOCOS.FNT", "ENDING.EXE")


def collect(game: Path) -> dict:
    files = {}
    for child in game.iterdir():
        name = child.name.upper()
        if child.is_file() and name in ROOT_FILES:
            files[name] = child
        elif child.is_dir() and name in FOLDERS:
            for f in child.rglob("*"):
                rel = f"{name}/{f.relative_to(child).as_posix().upper()}"
                if not f.is_file() or rel.endswith(".BAK") or (name == "DATA" and f.name.upper().startswith("SAVE")):
                    continue
                files[rel] = f
        elif child.is_dir() and name == "ORIDATA":
            for f in child.glob("*"):
                if f.is_file() and f.suffix.upper() == ".LST":
                    files[f"DATA/{f.name.upper()}"] = f
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=Path, default=REPO / "private" / "protocoss")
    ap.add_argument("--also", type=Path, action="append", default=[])
    ap.add_argument("--out", type=Path, default=REPO / "data" / "manifest.json")
    args = ap.parse_args()
    files = collect(args.game)
    others = [collect(g) for g in args.also]
    entries = []
    for rel in sorted(files):
        data = files[rel].read_bytes()
        entry = {"path": rel, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        alternates = []
        for other in others:
            if rel not in other:
                continue
            alt = other[rel].read_bytes()
            item = {"size": len(alt), "sha256": hashlib.sha256(alt).hexdigest()}
            if item["sha256"] != entry["sha256"] and item not in alternates:
                alternates.append(item)
        if alternates:
            entry["alternates"] = alternates
        entries.append(entry)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps({"version": 1, "files": entries}, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(entries)} files -> {args.out}")


if __name__ == "__main__":
    main()
