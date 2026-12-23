#!/usr/bin/env python3
"""LE 실행 파일을 평면 이미지로 바꿔 Ghidra 프로젝트로 불러오고 자동 분석한다.

    python tools/ghidra_import.py work/extracted/PROTOCOS.EXE

- Ghidra 설치 폴더는 환경 변수 GHIDRA_INSTALL_DIR 또는 --ghidra 로 준다.
- 결과 프로젝트: work/ghidra/protocoss.gpr (git 제외). 같은 이름의 프로그램이 있으면 덮어쓴다.
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import le_flatten  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exe", type=Path)
    ap.add_argument("--ghidra", default=os.environ.get("GHIDRA_INSTALL_DIR"),
                    help="Ghidra 설치 폴더 (기본: GHIDRA_INSTALL_DIR)")
    ap.add_argument("--project-dir", type=Path, default=REPO / "work" / "ghidra")
    ap.add_argument("--project-name", default="protocoss")
    args = ap.parse_args()
    if not args.ghidra:
        sys.exit("Ghidra 설치 폴더를 GHIDRA_INSTALL_DIR 또는 --ghidra 로 지정하세요.")

    out_dir = REPO / "work" / "extracted"
    out_dir.mkdir(parents=True, exist_ok=True)
    info, bin_path, json_path = le_flatten.write_flat(args.exe, out_dir / f"{args.exe.stem}.flat")
    base = info["image_base"]

    headless = Path(args.ghidra) / "support" / ("analyzeHeadless.bat" if os.name == "nt" else "analyzeHeadless")
    args.project_dir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(headless), str(args.project_dir), args.project_name,
        "-import", str(bin_path), "-overwrite",
        "-loader", "BinaryLoader",
        "-loader-baseAddr", hex(base),
        "-processor", "x86:LE:32:default",
        "-cspec", "gcc",
        "-scriptPath", str(REPO / "tools" / "ghidra"),
        "-preScript", "ProtocossLeSetup.java", str(json_path),
        "-postScript", "ProtocossWatcom.java",
    ]
    print(" ".join(cmd))
    sys.exit(subprocess.call(cmd))


if __name__ == "__main__":
    main()
