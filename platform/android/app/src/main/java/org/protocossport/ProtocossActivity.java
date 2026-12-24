package org.protocossport;

import org.libsdl.app.SDLActivity;

/**
 * 앱의 메인 액티비티. SDL이 libSDL3.so 와 libmain.so 를 불러 엔진의 SDL_main 을 실행한다.
 * 공개판은 ImportActivity 가 원본 데이터를 가져온 뒤 이 화면을 연다. 터치 조작은 엔진 쪽(src/app/touch_overlay)에서 그린다.
 */
public class ProtocossActivity extends SDLActivity {
}
