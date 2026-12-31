# 제3자 소프트웨어

빌드할 때 받아 함께 링크하는 외부 소스와 그 라이선스다. 배포물(APK, 실행 파일)에는 이 고지를 함께 넣는다.

공개판 APK에는 이 프로젝트와 아래 두 라이브러리의 라이선스 전문을 묶은 [`data/NOTICE.txt`](../data/NOTICE.txt)가 들어가고, 데이터 가져오기 화면의 "라이선스" 단추로 볼 수 있다. 라이브러리 판을 바꾸면 이 파일도 새 원문으로 고친다. APK를 다른 곳(블로그 등)에 올릴 때도 이 고지를 함께 싣는다.

## SDL3

- 출처: <https://github.com/libsdl-org/SDL> (릴리스 3.4.22, `cmake/SDL3.cmake`에서 받는다)
- 라이선스: zlib

## ymfm

- 출처: <https://github.com/aaronsgiles/ymfm> (커밋 `7c14828549bcfc0fde5347aa32518eb25386d68b`, `cmake/ymfm.cmake`에서 받는다)
- 용도: OPL2(YM3812) FM 합성 에뮬레이터. 음악(MFA) 재생에 쓴다.
- 라이선스: BSD 3-Clause

```
BSD 3-Clause License

Copyright (c) 2021, Aaron Giles
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
