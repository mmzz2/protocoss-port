#!/usr/bin/env python3
"""원본 DOS판을 DOSBox-X로 실행한다 (포트와 비교할 레퍼런스).

    python tools/run_reference.py

- 원본 폴더(private/protocoss/)는 건드리지 않는다. 처음 실행할 때 private/reference/game/ 에
  작업용 사본을 만들고, 이후에는 그 사본으로 실행한다. 세이브도 사본에 쌓인다.
- 캡처(스크린샷, 녹음, OPL)는 private/reference/captures/ 에 저장된다.
- DOSBox-X 위치는 --dosbox, 환경 변수 DOSBOX_X, work/tools/dosbox-x/ 순서로 찾는다.
- 게임 시작 시 원본 런처가 암호표 확인을 요구한다. 원본 패키지의 암호표를 참고해 입력한다.
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def find_dosbox(explicit):
    if explicit:
        return Path(explicit)
    if os.environ.get("DOSBOX_X"):
        return Path(os.environ["DOSBOX_X"])
    tools = REPO / "work" / "tools" / "dosbox-x"
    for name in ("dosbox-x.exe", "dosbox-x"):
        for path in sorted(tools.rglob(name)):
            if "SDL2" not in str(path):
                return path
    found = shutil.which("dosbox-x")
    return Path(found) if found else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dosbox", help="dosbox-x 실행 파일")
    ap.add_argument("--source", type=Path, default=REPO / "private" / "protocoss",
                    help="원본 게임 폴더 (사본을 만들 때만 읽는다)")
    ap.add_argument("--workdir", type=Path, default=REPO / "private" / "reference" / "game",
                    help="실행에 쓰는 사본 폴더")
    ap.add_argument("--fresh", action="store_true", help="사본을 지우고 원본에서 다시 만든다")
    args = ap.parse_args()

    dosbox = find_dosbox(args.dosbox)
    if not dosbox or not dosbox.exists():
        sys.exit("DOSBox-X를 찾지 못했습니다. docs/BUILD.md 의 '레퍼런스 실행 환경'을 참고하세요.")

    if args.fresh and args.workdir.exists():
        shutil.rmtree(args.workdir)
    if not args.workdir.exists():
        if not args.source.exists():
            sys.exit(f"원본 게임 폴더가 없습니다: {args.source}")
        print(f"작업용 사본 생성: {args.workdir}")
        shutil.copytree(args.source, args.workdir)

    captures = REPO / "private" / "reference" / "captures"
    captures.mkdir(parents=True, exist_ok=True)

    cmd = [
        str(dosbox),
        "-conf", str(REPO / "tools" / "reference" / "dosbox-x.conf"),
        "-set", f"capture capture dir={captures}",
        "-c", f'mount c "{args.workdir}"',
        "-c", "c:",
        "-c", "AMOS.EXE",  # 원본 런처 (EMS는 설정 파일에서 끈다)
    ]
    sys.exit(subprocess.call(cmd))


if __name__ == "__main__":
    main()
