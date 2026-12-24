# 파일 형식 명세

원본 Protocoss 데이터 파일의 형식이다. 근거는 원본 실행 파일의 로더·그리기 함수 분석과, 설치본 전체를 디코딩해 본 결과다. 근거가 된 원본 함수는 주소(`PROTOCOS.EXE` 기준, 기준 주소 0x10000의 평면 이미지)로 적는다.

| 문서 | 대상 | 상태 |
|---|---|---|
| [palette.md](palette.md) | `*.PAL`, VIS 안의 팔레트 | 확정 |
| [font.md](font.md) | `HANGUL.FNT`, `ENGLISH.FNT`, 조합형 한글 | 확정 |
| [vis.md](vis.md) | `GRP/*.VIS` 애니메이션, `#4.VIS` 파노라마 | 확정 |
| [sprite.md](sprite.md) | `GRP/*.SPR`, `GRP/*.IMG`, `PEOPLE.SDA` | 확정 |
| [tables.md](tables.md) | `DATA/*.LST`, `DATA/*.GUP` | 구조 확정, 숫자 필드 의미는 일부만 |
| [map.md](map.md) | `MAP/AREAnn.MAP/SOC/MDA/SDA` | 구조 확정, 속성 비트는 3b에서 |
| [script.md](script.md) | `DATA/AREAnn.G&M` 이벤트 스크립트, 대사 문법 | 확정 (상점·문 등 명령 몇 개는 의미만) |
| [autoani.md](autoani.md) | `DATA/AUTOANI.nnn` 자동 연출 | 확정 |
| [battle.md](battle.md) | 전투 파일 (`MON_GRP`, `BACK.DAT`, `USER.ANI`, `BATxyy.MAP` 등), 게이지, 피해, 마법, 소환수 | 확정 |
| [save.md](save.md) | `DATA/START.DAT`, `DATA/SAVEn.DAT` 세이브 | 확정 (동료 기록의 칸 일부는 전투에서) |
| [mfa.md](mfa.md) | `S&W/*.MFA` 음악, OPL2 드라이버 | 확정 |
| [cutscene.md](cutscene.md) | 프롤로그(`PRO0.DAT`, `PRO*.VIS`), 엔딩(`END.MOV`, `#*.VIS`), 스크립트 VIS·파노라마 | 확정 |

애니메이션 정의(`ANI`)는 [battle.md](battle.md)에 적었다. 효과음(`EFF`)은 [03-engine.md](../03-engine.md#5-소리)에 적었다([02-porting-plan.md](../02-porting-plan.md#5-단계별-로드맵)).

## 공통 사항

- 정수는 모두 little-endian이다.
- 파일 이름은 대소문자를 가리지 않는다(DOS).
- 문자열은 조합형(Johab) 한글이며 NUL로 끝난다.
- 그림은 모두 256색 인덱스 색이다. 따로 적지 않으면 `DATA/PROTOCOS.PAL`을 쓴다.

## 화면 구조 (참고)

원본은 VGA **Mode X**(언체인드 256색, 4플레인)로 그린다. VRAM 한 줄은 88바이트(352픽셀)이고, 보이는 320×200 영역 주위에 여백이 있으며, 페이지 여러 장을 번갈아 쓴다. 스프라이트 형식이 플레인 단위인 것도 이 때문이다. 포트는 최종 화면만 재현하므로 VRAM 구조를 따라 할 필요는 없다.

## 확인 도구

| 도구 | 하는 일 |
|---|---|
| `tools/protocoss/` | 형식별 Python 디코더 |
| `tools/dump_assets.py` | 원본 전체를 PNG/JSON으로 내보내고 실패·손상을 보고한다 (`work/extracted/assets/`) |
| `tools/check_font_tables.py` | 한글 조합 규칙을 원본 실행 파일의 표와 대조한다 |
| `tools/protocoss/script.py` | G&M 디스어셈블러 (결과에 원본 대사가 들어가므로 `work/` 에만 쓴다) |
