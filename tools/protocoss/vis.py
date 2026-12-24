"""VIS 애니메이션 (docs/formats/vis.md).

전체 화면(320x200, 8비트 인덱스) 델타 압축 애니메이션. 프레임은 이전 프레임 위에 덧그린다.
"""
import struct

from . import palette as pal

WIDTH, HEIGHT = 320, 200
MAGIC = b"VIS"


class VisError(ValueError):
    pass


class TruncatedFrame(VisError):
    """프레임 데이터가 끝 표시 전에 끝났다."""


class Vis:
    def __init__(self, data):
        if len(data) < 0x307 or data[4:7] != MAGIC:
            raise VisError("not a VIS file")
        self.data = data
        self.truncated = False  # 손상된 프레임을 만났으면 True (그때까지 그린 화면을 낸다)
        self.block_count, self.frame_count = struct.unpack_from("<HH", data, 0)
        self.palette = pal.vga6_to_rgb(data[7:7 + pal.PALETTE_BYTES])
        p = 0x307
        # 블록 표: 블록마다 6바이트. 앞 u16 은 블록의 첫 프레임 번호, 나머지 4바이트는 아직 쓰임을 모른다.
        self.block_info = []
        for _ in range(self.block_count):
            first, extra = struct.unpack_from("<HI", data, p)
            self.block_info.append((first, extra))
            p += 6
        self.block_offsets = list(struct.unpack_from(f"<{self.block_count}I", data, p))

    def _block(self, index):
        o = self.block_offsets[index]
        unknown, frames, size = struct.unpack_from("<HHH", self.data, o)
        sizes = struct.unpack_from(f"<{frames}H", self.data, o + 6)
        start = o + 6 + 2 * frames
        return frames, sizes, self.data[start:start + size]

    def frames(self):
        """프레임마다 64000바이트 인덱스 화면(bytes)을 순서대로 낸다."""
        screen = bytearray(WIDTH * HEIGHT)
        produced = 0
        # 블록은 파일 안에서 재생 순서대로 놓여 있지 않을 수 있다. 원본은 프레임 번호로 블록을 찾는다 (0x0002C400).
        order = sorted(range(self.block_count), key=lambda b: self.block_info[b][0])
        for b in order:
            frames, sizes, stream = self._block(b)
            p = 0
            for f in range(frames):
                if produced >= self.frame_count:
                    return
                if sizes[f]:
                    try:
                        p = _decode_frame(stream, p + 4, screen)
                    except TruncatedFrame:
                        self.truncated = True
                        p = len(stream)
                produced += 1
                yield bytes(screen)


def _decode_frame(s, p, screen):
    """원본 프레임 디코더와 같은 동작. 다음 프레임의 시작 위치를 돌려준다."""
    o = 0
    n = len(screen)
    end = len(s)

    def need(count):
        # 끝 표시 없이 데이터가 끝났다 (손상된 파일). 원본은 버퍼 뒤의 쓰레기를 읽게 된다.
        if p + count > end:
            raise TruncatedFrame(p)

    def put(data):
        if o + len(data) > n:
            raise VisError(f"frame overruns screen ({o + len(data)} > {n})")
        screen[o:o + len(data)] = data

    while True:
        need(1)
        op = s[p]
        p += 1
        if op == 0x80:
            need(2)
            word = s[p] | (s[p + 1] << 8)
            p += 2
            if word == 0:
                return p
            count = word & 0x3FFF
            if not word & 0x8000:
                o += word & 0x7FFF                       # 건너뛰기
            elif not word & 0x4000:
                need(count)                              # 그대로 복사
                put(s[p:p + count])
                o += count
                p += count
            else:
                need(1)                                  # 한 색으로 채우기
                put(bytes([s[p]]) * count)
                o += count
                p += 1
        elif op == 0:
            need(2)                                      # 짧은 채우기
            count, value = s[p], s[p + 1]
            p += 2
            put(bytes([value]) * count)
            o += count
        elif op < 0x80:
            need(op)                                     # 짧은 복사
            put(s[p:p + op])
            o += op
            p += op
        else:
            o += op & 0x7F                               # 짧은 건너뛰기


# ---------------------------------------------------------------------------
# #4.VIS: VIS 형식이 아닌 원시 파노라마 (가로로 흐르는 배경)
# ---------------------------------------------------------------------------
STRIP_WIDTH = 8
STRIP_BYTES = STRIP_WIDTH * HEIGHT


def decode_panorama(data):
    """8x200 띠를 이어 붙인 그림과 끝의 팔레트 768바이트.

    띠 하나는 플레인 4개 x 200행 x 2바이트이고, 플레인 p 의 k번째 바이트는 띠 안의 x = p + 4k 다.
    (width, height, 픽셀 bytes, 팔레트 rgb) 를 돌려준다.
    """
    body = len(data) - pal.PALETTE_BYTES
    if body <= 0 or body % STRIP_BYTES:
        raise VisError("not a panorama")
    strips = body // STRIP_BYTES
    width = strips * STRIP_WIDTH
    pixels = bytearray(width * HEIGHT)
    for s in range(strips):
        base = s * STRIP_BYTES
        for i in range(STRIP_BYTES):
            plane, rest = divmod(i, 2 * HEIGHT)
            row, k = divmod(rest, 2)
            pixels[row * width + s * STRIP_WIDTH + plane + 4 * k] = data[base + i]
    return width, HEIGHT, bytes(pixels), pal.vga6_to_rgb(data[body:])
