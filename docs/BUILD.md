# 빌드와 자료 배치

이 문서는 원본 자료와 산출물을 어디에 두는지, 엔진과 분석 도구를 어떻게 빌드하고 실행하는지 정리한다.

## 1. 저장소 밖에 두는 폴더

git에 들어가지 않는 폴더는 `private/`와 `work/` 두 개뿐이다(`.gitignore`). 원본에서 나온 자료는 반드시 둘 중 하나에 둔다.

### `private/`: 원본과 비밀

다시 만들 수 없거나 공개하면 안 되는 자료다. 백업은 각자 관리한다.

| 경로 | 내용 |
|---|---|
| `private/protocoss/` | 원본 게임 설치본 전체 (`PROTOCOS.FNT`, `DATA/`, `GRP/`, `MAP/`, `S&W/` …). 개인판 빌드와 테스트가 이 폴더를 읽는다 |
| `private/protocoss/ORIData/` | 수정되지 않은 원본 `.LST` (설치본에 있는 경우). 기준 데이터로 쓴다 |
| `private/reference/game/` | 레퍼런스 실행용 원본 사본. 플레이하며 쌓인 세이브가 여기에 남는다 |
| `private/reference/captures/` | DOSBox-X 캡처: 스크린샷, 녹음, OPL 캡처, 메모리 덤프 |
| `private/branding/` | 개인판 아이콘 등 원작에서 나온 이미지 |
| `private/android/` | 서명 키와 키 설정 파일 (공개판 키, 개인판 키) |

### `work/`: 다시 만들 수 있는 산출물

지워도 명령을 다시 실행하면 생긴다.

| 경로 | 내용 | 만드는 방법 |
|---|---|---|
| `work/extracted/` | 압축 해제 결과 (`PROTOCOS.EXE` 등), 평면 이미지, 포맷 덤프 (PNG, JSON) | `tools/` 스크립트 |
| `work/ghidra/` | Ghidra 프로젝트 | `tools/ghidra_import.py` |
| `work/tools/` | 내려받은 외부 도구 (DOSBox-X 포터블 등) | 수동 |
| `work/fonts/` | 원본 글꼴에서 만든 비트맵 글꼴 (개인판) | `tools/` 스크립트 |
| `work/third_party/fonts/` | 내려받은 자유 라이선스 글꼴 | 수동 또는 스크립트 |
| `work/fonts-pub/` | 위 글꼴에서 만든 비트맵 글꼴 (공개판) | `tools/` 스크립트 |
| `work/build/` | CMake 빌드 | CMake |
| `work/dist/` | 개인판 배포본 (APK 등). **외부에 공유하지 않는다** | Gradle |
| `work/dist2/` | 공개판 배포본 | Gradle |
| `work/*.log` | 로그 | |

## 2. 원본 준비

1. 가지고 있는 원본 게임 설치본을 `private/protocoss/`에 복사한다. 파일 이름의 대소문자는 상관없다.
2. 분석용으로 본 게임 실행 파일을 풀어낸다.

   ```sh
   python tools/fnt_extract.py private/protocoss/PROTOCOS.FNT work/extracted
   ```

   지원 판본이면 `work/extracted/PROTOCOS.EXE`의 MD5가 `cc0e7aba8c2056d40a0aecd144cb2239`(1996년 판)이거나 `d8f12072bc6fc32e6744768a529e356a`(2023년 수정판)다. 분석 문서의 원본 주소는 1996년 판 기준이다.

## 3. 빌드

### 3.1 필요한 도구

| 도구 | 버전 | 비고 |
|---|---|---|
| CMake | 3.24 이상 | Android SDK에 들어 있는 CMake 4.1.2를 그대로 써도 된다 |
| C++17 컴파일러 | | Windows는 Visual Studio 2022 |
| JDK | 17 이상 | Android Studio에 들어 있는 JDK를 쓰면 된다 (`JAVA_HOME`) |
| Android SDK | compileSdk 36, NDK 29.0.14206865, CMake 4.1.2 | `ANDROID_HOME` 또는 `platform/android/local.properties`의 `sdk.dir` |
| Python | 3.10 이상 | `tools/` 스크립트 |

SDL3(3.4.22)은 빌드할 때 자동으로 받는다. 데스크톱은 CMake FetchContent가 빌드 폴더에, Android는 Gradle이 `platform/android/.sdl/`에 받고 SHA-256을 확인한다. OPL2 에뮬레이터 ymfm은 고정한 커밋을 CMake FetchContent가 받는다(SHA-256 확인, 이미 받아 둔 소스가 있으면 `-DPROTOCOSS_YMFM_SOURCE_DIR=<경로>`). 라이선스는 [THIRD_PARTY.md](THIRD_PARTY.md).

### 3.2 데스크톱 (개발용)

```sh
cmake -S . -B work/build/desktop
cmake --build work/build/desktop --config Debug
```

실행 파일은 `work/build/desktop/src/Debug/protocoss.exe`(Windows)다. 원본 데이터는 다음 순서로 찾는다.

1. `--data <폴더>` 인자
2. 환경 변수 `PROTOCOSS_DATA`
3. 저장소의 `private/protocoss/`

### 3.3 Android

`platform/android/`에서 실행한다.

```sh
./gradlew assemblePubDebug        # 공개판
./gradlew assemblePersonalDebug   # 개인판 (private/protocoss/ 필요)
./gradlew assemblePubRelease      # 공개판 릴리스 (서명 설정이 있으면 서명된다)
```

| 판 | applicationId | 데이터 |
|---|---|---|
| `pub` | `gradle.properties`의 `protocoss.applicationId` | 넣지 않는다. 첫 화면(`ImportActivity`)에서 사용자가 원본 폴더나 ZIP을 고르면 앱 전용 저장소의 `game/`으로 복사하고, `data/manifest.json`(파일 이름·크기·해시만)과 대조한다 |
| `personal` | 위 값 + `.personal` | `private/protocoss/`에서 실행에 필요한 파일만 골라 에셋 `game/`으로 넣는다(`DATA`, `GRP`, `MAP`, `S&W`, 글꼴 두 개, `PROTOCOS.FNT`, `ENDING.EXE`). `ORIData/`의 원본 `.LST`가 있으면 그것을 쓰고, 세이브와 `.bak`은 뺀다 |

공개판을 빌드하면 `checkPubApk`가 APK를 열어, 에셋에 `game/`이나 원본 데이터의 확장자(`.VIS`, `.FNT`, `.MFA` 등)가 있으면 실패시킨다. 원본 판본이 바뀌면 `python tools/make_data_manifest.py`로 `data/manifest.json`을 다시 만든다. 다른 판의 폴더를 `--also`로 더 주면, 기준 판과 다른 파일에 그 판의 크기·해시를 `alternates`로 더한다(지금은 2023년 수정판의 `PROTOCOS.FNT`). 가져오기 화면은 기준 판이나 `alternates` 가운데 하나와 같으면 받아들인다.

**릴리스 서명**: `private/android/`에 키와 설정 파일을 두면 해당 판의 release 빌드가 서명된다. 없으면 서명되지 않은 APK가 나온다. 키는 판마다 따로 만든다(JDK의 `keytool`). 키와 비밀번호는 저장소에 넣지 않는다.

```sh
keytool -genkeypair -v -keystore private/android/pub.jks -alias pub -keyalg RSA -keysize 4096 -validity 10000
```

```properties
# private/android/keystore-pub.properties (개인판은 keystore-personal.properties)
storeFile=pub.jks          # private/android/ 기준 상대 경로
storePassword=...
keyAlias=...
keyPassword=...
```

## 4. 분석 도구

| 스크립트 | 하는 일 |
|---|---|
| `tools/fnt_extract.py` | `PROTOCOS.FNT`에서 본 게임 실행 파일을 풀어낸다 (2절) |
| `tools/le_flatten.py` | LE 실행 파일에 재배치를 적용해 평면 메모리 이미지(`.flat.bin`)와 정보(`.flat.json`)를 만든다 |
| `tools/ghidra_import.py` | 위 이미지를 Ghidra 프로젝트 `work/ghidra/protocoss`로 불러와 자동 분석한다 |
| `tools/ghidra_decompile.py` | 함수(주소, 참조하는 문자열이나 데이터)를 디컴파일해 `work/re/`에 쓴다 |
| `tools/run_reference.py` | 원본을 DOSBox-X로 실행한다 (레퍼런스) |
| `tools/dump_assets.py` | 원본 그래픽·글꼴·표를 PNG/JSON으로 내보내고 디코딩 실패를 보고한다 (`work/extracted/assets/`) |
| `tools/check_font_tables.py` | 한글 조합 규칙을 원본 실행 파일의 표와 대조한다 |
| `tools/verify_engine.py` | C++ 엔진을 Python 디코더와 원본 스크린샷에 대조한다 ([03-engine.md](03-engine.md#14-검증)). 데스크톱 빌드가 먼저 필요하다 |

### 4.1 Ghidra

Ghidra 12에는 LE 형식 로더가 없다. `tools/ghidra_import.py`가 다음 순서로 처리한다.

1. LE를 재배치가 적용된 평면 이미지로 바꿔 raw binary로 불러온다.
2. `tools/ghidra/ProtocossLeSetup.java`(분석 전): 객체별 메모리 블록과 엔트리를 잡는다. 재배치 정보에서 얻은 코드 주소를 디스어셈블하고, 데이터에서 가리키는 코드는 함수로 만든다. 간접 호출로만 닿는 함수가 많아서 이 단계가 필요하다.
3. `tools/ghidra/ProtocossWatcom.java`(분석 후): Watcom 레지스터 호출 규약(`__watcall`: 인자 EAX, EDX, EBX, ECX)을 추가해 모든 함수에 적용한다. 이 단계가 없으면 디컴파일 결과에서 인자가 사라진다.

```sh
# GHIDRA_INSTALL_DIR 에 Ghidra 설치 폴더, JAVA_HOME 에 JDK 21 이상
python tools/ghidra_import.py work/extracted/PROTOCOS.EXE
```

분석이 끝나면 Ghidra에서 `work/ghidra/protocoss.gpr`을 연다. 다시 실행하면 프로그램을 덮어쓰므로 Ghidra에서 붙인 이름과 주석이 사라진다. 그래서 처음 한 번만 실행한다.

헤드리스로 함수를 디컴파일해 읽을 수도 있다. 결과는 원본 코드에서 나온 것이므로 `work/re/`에만 둔다.

```sh
python tools/ghidra_decompile.py work/re/font.c 0x14108 ref:0x79320 "HANGUL.FNT"
#   0x<주소>       그 주소의 함수
#   ref:0x<주소>   그 데이터를 참조하는 함수
#   문자열         그 문자열을 참조하는 함수
```

### 4.2 레퍼런스 실행 환경 (DOSBox-X)

1. [DOSBox-X](https://dosbox-x.com/) Windows 포터블 배포본을 `work/tools/dosbox-x/`에 풀거나, 설치 후 환경 변수 `DOSBOX_X`에 실행 파일 경로를 준다.
2. `python tools/run_reference.py`로 실행한다.
   - 처음 실행할 때 `private/protocoss/`를 `private/reference/game/`에 복사해 그 사본으로 실행한다. 원본 폴더는 바뀌지 않는다.
   - 원본 런처가 시작할 때 암호표 확인을 요구한다. 원본 패키지의 암호표를 보고 입력한다.
   - 스크린샷(Ctrl+F5) 등 캡처는 `private/reference/captures/`에 저장된다.
   - 설정은 `tools/reference/dosbox-x.conf`에 있다(SB16 220/7/1, EMS 끔).

## 5. 공개 전 확인

- `git status`와 커밋 내용에 원본 유래 파일이 없는지 확인한다.
- 공개판 APK에 원본 데이터가 들어가지 않았는지 확인한다(공개판 빌드마다 `checkPubApk`가 자동으로 검사한다).
- 문서와 주석에 로컬 경로, 개인 정보, 키가 없는지 확인한다.
