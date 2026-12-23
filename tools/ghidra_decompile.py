#!/usr/bin/env python3
"""Ghidra 프로젝트(tools/ghidra_import.py 로 만든 것)에서 함수를 디컴파일해 파일로 쓴다.

    python tools/ghidra_decompile.py work/re/vis.c "GRP\\OPEN" 0x4a1c0

대상: 0x<주소> 는 그 주소의 함수, ref:0x<주소> 는 그 데이터를 참조하는 함수,
callers:0x<주소> 는 그 함수를 부르는 함수, range:0x<시작>-0x<끝> 은 그 사이에서 시작하는 함수 전부,
tree:0x<주소> 는 그 함수와 거기서 (재귀로) 부르는 함수 전부, 그 밖은 그 문자열을 참조하는 함수.
결과는 원본 코드에서 나온 것이므로 work/ 아래에만 둔다 (공개 저장소에 넣지 않는다).
Ghidra 설치 폴더는 GHIDRA_INSTALL_DIR 또는 --ghidra 로 준다.
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path)
    ap.add_argument("targets", nargs="+")
    ap.add_argument("--ghidra", default=os.environ.get("GHIDRA_INSTALL_DIR"))
    ap.add_argument("--project-dir", type=Path, default=REPO / "work" / "ghidra")
    ap.add_argument("--project-name", default="protocoss")
    ap.add_argument("--program", default="PROTOCOS.flat.bin")
    args = ap.parse_args()
    if not args.ghidra:
        sys.exit("Ghidra 설치 폴더를 GHIDRA_INSTALL_DIR 또는 --ghidra 로 지정하세요.")

    args.out.parent.mkdir(parents=True, exist_ok=True)
    targets_file = args.out.resolve().with_suffix(".targets.txt")
    targets_file.write_text("\n".join(args.targets) + "\n", encoding="utf-8")
    headless = Path(args.ghidra) / "support" / ("analyzeHeadless.bat" if os.name == "nt" else "analyzeHeadless")
    cmd = [str(headless), str(args.project_dir), args.project_name,
           "-process", args.program, "-noanalysis",
           "-scriptPath", str(REPO / "tools" / "ghidra"),
           "-postScript", "ProtocossDecompile.java", str(args.out.resolve()), str(targets_file)]
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    for line in (r.stdout + r.stderr).splitlines():
        if "ProtocossDecompile" in line or "ERROR" in line:
            print(line)
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
