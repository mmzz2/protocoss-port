# protocoss-port

1996년 DOS 롤플레잉 게임 **프로토코스: 신들의 예언서**를 Android에서 돌리기 위한 엔진 재구현 프로젝트입니다.

원본 실행 파일을 분석해 같은 동작의 엔진을 C++와 SDL3로 새로 작성하고, 원본 데이터 파일은 그대로 읽습니다.

> **원본 게임은 포함되어 있지 않습니다.** 이 저장소에는 직접 작성한 코드와 문서만 있습니다. 엔진을 실행하려면 직접 가지고 있는 원본 게임 파일이 필요합니다.

## 상태

9단계(Android)까지 진행했습니다. 타이틀, 새 게임의 첫 연출, 필드 이동과 대화·스크립트 사건, 필드 메뉴(상태, 아이템, 장비, 마법, 음량), 저장과 이어 하기, 상점과 여관, 전투(무작위 전투, 공격, 아이템, 마법, 소환수, 막기·도망, 경험치·레벨업)가 동작합니다. FM 음악(원본 AdLib 드라이버를 옮기고 OPL2는 ymfm으로 흉내 냄), 프롤로그와 엔딩도 나옵니다. Android에서는 터치 조작과 게임패드로 플레이할 수 있고, 공개판은 가지고 있는 원본 게임을 가져와 실행합니다. 원본에 없는 포트 설정 화면(데스크톱 F1, 게임패드 Select, 터치는 오른쪽 위 단추)에서 치트와 편의 기능(경험치·돈 배수, 무적, 게임 속도 2배, 아무 데서나 저장 등)을 켜고 끌 수 있습니다([docs/03-engine.md](docs/03-engine.md#15-치트와-포트-설정-화면)). 진행 계획은 [docs/02-porting-plan.md](docs/02-porting-plan.md)를 보세요.

## 문서

- [docs/01-game-analysis.md](docs/01-game-analysis.md): 원본 게임 분석
- [docs/02-porting-plan.md](docs/02-porting-plan.md): 포팅 계획
- [docs/03-engine.md](docs/03-engine.md): 엔진 구조와 검증
- [docs/formats/](docs/formats/README.md): 원본 파일 형식
- [docs/BUILD.md](docs/BUILD.md): 빌드 방법과 자료 배치

## 라이선스

이 프로젝트의 코드와 문서는 [MIT 라이선스](LICENSE)를 따릅니다. 빌드할 때 받아 쓰는 외부 소스(SDL3, ymfm)의 라이선스는 [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md)에 있습니다. 원본 게임의 데이터와 실행 파일에 대한 권리는 원 권리자에게 있습니다.
