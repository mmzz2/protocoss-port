# 팔레트

**파일**: `DATA/PROTOCOS.PAL`(기본), `GRP/NOONTI.PAL`, VIS 파일 머리 안의 팔레트, `#4.VIS` 끝

| 오프셋 | 크기 | 내용 |
|---|---|---|
| 0 | 768 | 256색 × (R, G, B). 성분마다 1바이트, 값은 0~63 (VGA DAC 6비트) |

8비트로 넓힐 때는 `v8 = (v6 << 2) | (v6 >> 4)`를 쓴다(63 → 255).

원본은 팔레트를 단계적으로 곱해 페이드 인/아웃한다. 예를 들어 VIS 재생은 64단계 페이드를 쓴다(`0x000134B8`). 페이드 규칙은 화면 효과를 구현하는 단계에서 정리한다.

**구현**: `tools/protocoss/palette.py`, `src/core/gfx/framebuffer.cpp`(`Palette::LoadVga6`)
