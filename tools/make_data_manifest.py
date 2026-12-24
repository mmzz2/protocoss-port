#!/usr/bin/env python3
"""공개판이 가져온 원본 데이터를 대조할 해시 목록 data/manifest.json 을 만든다.

목록에는 파일 이름, 크기, SHA-256 만 담는다 (원본 내용은 담지 않는다. docs/02-porting-plan.md 3.4절).
대상은 앱이 가져오는 파일과 같다: DATA, GRP, MAP, S&W 폴더, HANGUL.FNT, ENGLISH.FNT, PROTOCOS.FNT, ENDING.EXE.
ORIData/*.LST 가 있으면 수정되지 않은 원본으로 보고 DATA/ 의 같은 이름 대신 쓴다. 세이브(DATA/SAVE*.DAT)는 뺀다.

사용법: python tools/make_data_manifest.py [--game private/protocoss] [--out data/manifest.json]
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
    ap.add_argument("--out", type=Path, default=REPO / "data" / "manifest.json")
    args = ap.parse_args()
    files = collect(args.game)
    entries = []
    for rel in sorted(files):
        data = files[rel].read_bytes()
        entries.append({"path": rel, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps({"version": 1, "files": entries}, indent=1) + "\n", encoding="utf-8")
    print(f"{len(entries)} files -> {args.out}")


if __name__ == "__main__":
    main()
