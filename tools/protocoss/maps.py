"""필드 맵 (docs/formats/map.md).

근거: 지역 색인 0x0001E9B0, 맵 로더 0x0001E1BC, 타일셋 로더 0x0001E864, 맵 그리기 0x0001E014/0x0001F108.

  AREAnn.MDA  u32 개수, u32 오프셋 x 개수   -> AREAnn.MAP 안의 맵 위치
  AREAnn.SDA  u32 개수, u32 오프셋 x 개수   -> AREAnn.SOC 안의 타일셋 위치
  AREAnn.SOC  타일셋: 2바이트, 팔레트 768, 타일 그림 64000바이트 (8x8 타일 1000개, 타일당 64바이트),
              u16 x 1000 (속성 A), u16 x 1000 (속성 B), 0x800 바이트
  AREAnn.MAP  맵: 머리 0x30, 칸 u32 x (폭 x 높이), 출구 8바이트 x n, 인물 0x36 x n, 트리거 0x14 x n
"""
import struct

from . import palette as pal

TILE = 8
SCREEN_COLS, SCREEN_ROWS = 40, 25
TILESET_PIXELS = 320 * 200


def offset_table(data):
    n = struct.unpack_from("<I", data, 0)[0]
    return list(struct.unpack_from(f"<{n}I", data, 4))


class Tileset:
    def __init__(self, soc, offset):
        p = offset + 2
        self.palette = pal.vga6_to_rgb(soc[p:p + 768])
        p += 768
        self.pixels = soc[p:p + TILESET_PIXELS]
        p += TILESET_PIXELS
        self.attr_a = list(struct.unpack_from("<1000H", soc, p))
        p += 2000
        self.attr_b = list(struct.unpack_from("<1000H", soc, p))
        p += 2000
        self.extra = soc[p:p + 0x800]

    def tile(self, index):
        """타일 index 의 8x8 픽셀 (행 우선 64바이트).

        타일 그림은 타일마다 64바이트이고, 플레인 4개 x 8행 x 2바이트 순서다.
        플레인 p 의 행 y 에서 k번째 바이트는 타일 안의 (x = p + 4k, y) 다 (그리기 0x0002D19E).
        """
        raw = self.pixels[index * 64:(index + 1) * 64]
        out = bytearray(64)
        for i, c in enumerate(raw):
            plane, rest = divmod(i, 16)
            y, k = divmod(rest, 2)
            out[y * TILE + plane + 4 * k] = c
        return bytes(out)


class Map:
    HEADER = 0x30

    def __init__(self, data, offset):
        h = data[offset:offset + self.HEADER]
        self.header = h
        self.screens_w, self.screens_h = h[2], h[3]
        self.source_name = h[4:4 + 12].split(b"\0")[0].decode("ascii", errors="replace")
        self.tileset = h[0x20]
        counts = h[0x21], h[0x22], h[0x23]
        self.encounters = h[0x24]
        sfx_count = h[0x25]
        self.sfx = list(h[0x26:0x26 + sfx_count])
        self.width = self.screens_w * SCREEN_COLS
        self.height = self.screens_h * SCREEN_ROWS
        p = offset + self.HEADER
        n = self.width * self.height
        self.cells = list(struct.unpack_from(f"<{n}I", data, p))
        p += 4 * n
        # 타일 애니메이션 범위 (u16 x, y, 폭, 높이; 칸 단위). 3a 에서는 출구로 잘못 짐작했었다.
        self.exits = [data[p + 8 * i:p + 8 * (i + 1)] for i in range(counts[0])]
        p += 8 * counts[0]
        self.people = [data[p + 0x36 * i:p + 0x36 * (i + 1)] for i in range(counts[1])]
        p += 0x36 * counts[1]
        self.triggers = [data[p + 0x14 * i:p + 0x14 * (i + 1)] for i in range(counts[2])]
        p += 0x14 * counts[2]
        self.end = p

    def tile_at(self, x, y):
        return self.cells[y * self.width + x] & 0xFFF

    def flags_at(self, x, y):
        return self.cells[y * self.width + x] >> 12


class Area:
    def __init__(self, game_dir, area):
        from pathlib import Path
        d = Path(game_dir) / "MAP"
        self.map_data = (d / f"AREA{area:02d}.MAP").read_bytes()
        self.soc = (d / f"AREA{area:02d}.SOC").read_bytes()
        self.map_offsets = offset_table((d / f"AREA{area:02d}.MDA").read_bytes())
        self.tileset_offsets = offset_table((d / f"AREA{area:02d}.SDA").read_bytes())

    def map(self, index):
        return Map(self.map_data, self.map_offsets[index])

    def tileset(self, index):
        return Tileset(self.soc, self.tileset_offsets[index])


def render(m, ts):
    """맵 전체를 (폭, 높이, 인덱스 픽셀 bytes) 로 그린다."""
    w, h = m.width * TILE, m.height * TILE
    out = bytearray(w * h)
    cache = {}
    for ty in range(m.height):
        for tx in range(m.width):
            t = m.tile_at(tx, ty)
            if t not in cache:
                cache[t] = ts.tile(t)
            tile = cache[t]
            for y in range(TILE):
                o = (ty * TILE + y) * w + tx * TILE
                out[o:o + TILE] = tile[y * TILE:(y + 1) * TILE]
    return w, h, bytes(out)
