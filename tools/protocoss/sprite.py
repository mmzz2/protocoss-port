"""스프라이트와 UI 이미지 (docs/formats/sprite.md).

낱장 그림은 Mode X(4플레인 VGA)에 맞춘 "플레인별 열 RLE" 로 저장되어 있다.

    플레인 4개 반복:
      u8 열 개수                (0이면 그림 끝)
      열마다:
        u8 구간 개수
        구간마다: u8 건너뛸 행 수, u8 픽셀 수, 픽셀[픽셀 수]
    플레인 k 의 c번째 열은 화면 x = k + 4c 이다. 칠하지 않은 곳은 투명이다.

일부 파일은 그림 앞에 u16 폭, u16 높이 머리를 둔다 (HEADERED).
"""
import struct

TRANSPARENT = -1


class SpriteError(ValueError):
    pass


class Sprite:
    def __init__(self, width, height, pixels):
        self.width, self.height = width, height
        self.pixels = pixels  # 행 우선 목록, 투명은 TRANSPARENT

    def to_image(self, palette_rgb):
        from PIL import Image
        im = Image.new("RGBA", (max(self.width, 1), max(self.height, 1)), (0, 0, 0, 0))
        px = im.load()
        for y in range(self.height):
            for x in range(self.width):
                c = self.pixels[y * self.width + x]
                if c != TRANSPARENT:
                    r, g, b = palette_rgb[c]
                    px[x, y] = (r, g, b, 255)
        return im


def decode_planar(data, p=0, end=None):
    """플레인별 열 RLE 를 풀어 (Sprite, 끝 위치) 를 돌려준다."""
    end = len(data) if end is None else end
    spans = []  # (x, y, 픽셀들)
    for plane in range(4):
        if p >= end:
            raise SpriteError("data ended before plane header")
        columns = data[p]
        p += 1
        if columns == 0:
            break
        for c in range(columns):
            if p >= end:
                raise SpriteError("data ended in column header")
            n = data[p]
            p += 1
            if n == 0:
                raise SpriteError("column with zero spans")
            y = 0
            for _ in range(n):
                if p + 2 > end:
                    raise SpriteError("data ended in span header")
                skip, count = data[p], data[p + 1]
                p += 2
                y += skip
                if p + count > end:
                    raise SpriteError("data ended in span pixels")
                spans.append((plane + 4 * c, y, data[p:p + count]))
                p += count
                y += count
    width = max((x + 1 for x, _, _ in spans), default=0)
    height = max((y + len(px) for _, y, px in spans), default=0)
    pixels = [TRANSPARENT] * (width * height)
    for x, y, px in spans:
        for i, c in enumerate(px):
            pixels[(y + i) * width + x] = c
    return Sprite(width, height, pixels), p


def decode(data, p=0, end=None, headered=False):
    """낱장 그림 하나. headered 이면 u16 폭/높이 머리를 읽어 크기를 그 값으로 맞춘다."""
    if headered:
        w, h = struct.unpack_from("<HH", data, p)
        sprite, q = decode_planar(data, p + 4, end)
        if sprite.width > w or sprite.height > h:
            raise SpriteError(f"pixels outside declared size {w}x{h}")
        pixels = [TRANSPARENT] * (w * h)
        for y in range(sprite.height):
            for x in range(sprite.width):
                pixels[y * w + x] = sprite.pixels[y * sprite.width + x]
        return Sprite(w, h, pixels), q
    return decode_planar(data, p, end)


# ---------------------------------------------------------------------------
# 묶음 파일
# ---------------------------------------------------------------------------

def counted_bank(data, base=0):
    """u32 개수 n, u32 오프셋 n개, u32 데이터 크기, 데이터.
    항목 i 는 데이터 안의 [오프셋 i, 오프셋 i+1) 구간 (마지막은 데이터 끝까지).
    IMG 파일, MONSTER/EFFECT/BAT-MENU/SMALL.SPR, USER.SPR 의 각 인물이 이 형식이다."""
    n = struct.unpack_from("<I", data, base)[0]
    offsets = struct.unpack_from(f"<{n}I", data, base + 4)
    size = struct.unpack_from("<I", data, base + 4 + 4 * n)[0]
    start = base + 8 + 4 * n
    bounds = list(offsets) + [size]
    return [(start + bounds[i], start + bounds[i + 1]) for i in range(n)]


def user_bank(data):
    """USER.SPR: 첫 항목의 오프셋으로 개수를 알 수 있는 u32 오프셋 표 뒤에 인물별 counted_bank."""
    first = struct.unpack_from("<I", data, 0)[0]
    offsets = struct.unpack_from(f"<{first // 4}I", data, 0)
    return [counted_bank(data, o) for o in offsets]


def frame_set(data, base=0, end=None, count=12):
    """u32 오프셋 count 개 뒤에 데이터. 오프셋은 데이터 시작 기준. 항목 구간 목록을 돌려준다.
    EXTRA.SPR, PRESS.IMG, PEOPLE.SPR 의 인물 하나가 이 형식이다 (12프레임)."""
    end = len(data) if end is None else end
    offsets = struct.unpack_from(f"<{count}I", data, base)
    start = base + 4 * count
    bounds = [start + o for o in offsets] + [end]
    return [(bounds[i], bounds[i + 1]) for i in range(count)]


def single(data):
    """TIMETL.IMG: u32 크기 뒤에 머리 있는 낱장 하나."""
    size = struct.unpack_from("<I", data, 0)[0]
    return [(4, 4 + size)]


def indexed_bank(index_data, data, header_words=12):
    """PEOPLE.SDA + PEOPLE.SPR: SDA 는 u32 개수와 (u32 오프셋, u32 크기) 쌍.
    SPR 의 각 항목은 frame_set 형식이다. 인물마다 구간 목록을 돌려준다."""
    n = struct.unpack_from("<I", index_data, 0)[0]
    out = []
    for i in range(n):
        off, size = struct.unpack_from("<II", index_data, 4 + 8 * i)
        out.append(frame_set(data, off, off + size, header_words))
    return out
