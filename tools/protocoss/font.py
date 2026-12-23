"""비트맵 글꼴과 조합형 한글 (docs/formats/font.md).

HANGUL.FNT : 16x16 한글 자모 글리프, 8x4x4벌 (초성 8벌 x 20, 중성 4벌 x 22, 종성 4벌 x 28)
ENGLISH.FNT: 8x16 ASCII 글리프 256개
글리프는 한 줄에 (폭/8)바이트, 왼쪽 픽셀이 최상위 비트다.

벌 선택 규칙은 널리 쓰이는 8x4x4벌 방식이며, 원본 실행 파일의 표와 결과가 같음을 확인했다
(tools/check_font_tables.py).
"""

GLYPH_BYTES = 32
CHO_GLYPHS, JUNG_GLYPHS, JONG_GLYPHS = 20, 22, 28   # 0번은 채움(빈 글리프)
CHO_BULS, JUNG_BULS, JONG_BULS = 8, 4, 4

# 조합형 5비트 값 -> 자모 번호 (1부터, 0은 없음/채움)
#   초성: 2..20 -> ㄱ..ㅎ (1..19)
#   중성: 3..7, 10..15, 18..23, 26..29 -> ㅏ..ㅣ (1..21)
#   종성: 2..17, 19..29 -> ㄱ..ㅎ (1..27)
def _cho_index(v):
    return v - 1 if 2 <= v <= 20 else 0


# 중성 5비트 값의 구간 (시작 값, 자모 번호, 개수)
_JUNG_RANGES = ((3, 1, 5), (10, 6, 6), (18, 12, 6), (26, 18, 4))


def _jung_index(v):
    for start, first, count in _JUNG_RANGES:
        if start <= v < start + count:
            return first + v - start
    return 0


def _jong_index(v):
    if 2 <= v <= 17:
        return v - 1
    if 19 <= v <= 29:
        return v - 2
    return 0


# 중성 번호(1..21): ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ
_VERTICAL = {1, 2, 3, 4, 5, 6, 7, 8, 21}          # 세로 모음 (ㅏ..ㅖ, ㅣ)
_HORIZONTAL = {9, 13, 14, 18, 19}                  # 가로 모음 (ㅗ ㅛ ㅜ ㅠ ㅡ)
_ROUND_O = {10, 11, 12, 20}                        # ㅗ 계열 이중 모음과 ㅢ (ㅘ ㅙ ㅚ ㅢ)
_ROUND_U = {15, 16, 17}                            # ㅜ 계열 이중 모음 (ㅝ ㅞ ㅟ)
_CHO_GK = {1, 16}                                  # 초성 ㄱ, ㅋ


def cho_bul(jung, has_jong):
    """초성 벌: 중성 모양과 받침 유무로 정한다."""
    if jung == 0:
        return 0
    if has_jong:
        if jung in _VERTICAL:
            return 5
        if jung in _HORIZONTAL:
            return 6
        return 7
    if jung in _HORIZONTAL:
        return 1 if jung in (9, 13, 19) else 2       # ㅗㅛㅡ / ㅜㅠ
    if jung in _ROUND_O:
        return 3
    if jung in _ROUND_U:
        return 4
    return 0


def jung_bul(cho, has_jong):
    """중성 벌: 초성이 ㄱ/ㅋ(또는 없음)인지와 받침 유무로 정한다."""
    if cho == 0:
        return 0
    gk = cho in _CHO_GK
    if has_jong:
        return 2 if gk else 3
    return 0 if gk else 1


def jong_bul(jung):
    """종성 벌: 중성 묶음으로 정한다."""
    if jung == 0:
        return 0
    if jung in (1, 3, 10):                         # ㅏ ㅑ ㅘ
        return 0
    if jung in (2, 4, 6, 8, 11, 16):               # ㅐ ㅒ ㅔ ㅖ ㅙ ㅞ
        return 2
    if jung in _HORIZONTAL:                        # ㅗ ㅛ ㅜ ㅠ ㅡ
        return 3
    return 1                                       # ㅓ ㅕ ㅚ ㅝ ㅟ ㅢ ㅣ


class Font:
    def __init__(self, hangul, english):
        if len(hangul) != (CHO_BULS * CHO_GLYPHS + JUNG_BULS * JUNG_GLYPHS + JONG_BULS * JONG_GLYPHS) * GLYPH_BYTES:
            raise ValueError("unexpected HANGUL.FNT size")
        if len(english) != 256 * 16:
            raise ValueError("unexpected ENGLISH.FNT size")
        a = CHO_BULS * CHO_GLYPHS * GLYPH_BYTES
        b = a + JUNG_BULS * JUNG_GLYPHS * GLYPH_BYTES
        self.cho, self.jung, self.jong = hangul[:a], hangul[a:b], hangul[b:]
        self.english = english

    @classmethod
    def load(cls, root):
        from pathlib import Path
        root = Path(root)
        return cls((root / "HANGUL.FNT").read_bytes(), (root / "ENGLISH.FNT").read_bytes())

    def hangul_glyph(self, hi, lo):
        """조합형 두 바이트로 16x16 글리프(32바이트)를 만든다."""
        cho = _cho_index((hi >> 2) & 0x1F)
        jung = _jung_index(((hi & 3) << 3) | (lo >> 5))
        jong = _jong_index(lo & 0x1F)
        out = bytearray(GLYPH_BYTES)

        def blend(table, per_bul, bul, index):
            o = (bul * per_bul + index) * GLYPH_BYTES
            for i in range(GLYPH_BYTES):
                out[i] |= table[o + i]

        if cho:
            blend(self.cho, CHO_GLYPHS, cho_bul(jung, bool(jong)), cho)
        if jung:
            blend(self.jung, JUNG_GLYPHS, jung_bul(cho, bool(jong)), jung)
        if jong:
            blend(self.jong, JONG_GLYPHS, jong_bul(jung), jong)
        return bytes(out)

    def ascii_glyph(self, code):
        return self.english[code * 16:code * 16 + 16]

    def glyphs(self, data):
        """조합형 바이트열을 (폭, 글리프) 목록으로 바꾼다. 0x80 이상 바이트는 한글 두 바이트로 본다."""
        out = []
        i = 0
        while i < len(data):
            c = data[i]
            if c >= 0x80 and i + 1 < len(data):
                out.append((16, self.hangul_glyph(c, data[i + 1])))
                i += 2
            else:
                out.append((8, self.ascii_glyph(c)))
                i += 1
        return out


def render(font, data, fg=1):
    """조합형 바이트열을 1비트 이미지(행 목록)로 그린다. 반환: (폭, 높이, 픽셀 bytes)."""
    glyphs = font.glyphs(data)
    width = sum(w for w, _ in glyphs)
    pixels = bytearray(width * 16)
    x0 = 0
    for w, g in glyphs:
        stride = w // 8
        for y in range(16):
            for x in range(w):
                if g[y * stride + x // 8] & (0x80 >> (x % 8)):
                    pixels[y * width + x0 + x] = fg
        x0 += w
    return width, 16, bytes(pixels)
