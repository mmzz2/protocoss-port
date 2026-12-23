"""VGA 팔레트 (docs/formats/palette.md)."""

PALETTE_BYTES = 768


def vga6_to_rgb(data):
    """6비트(0~63) RGB 256색 768바이트를 8비트 [(r, g, b), ...] 로 바꾼다."""
    if len(data) < PALETTE_BYTES:
        raise ValueError(f"palette needs {PALETTE_BYTES} bytes, got {len(data)}")
    out = []
    for i in range(256):
        r, g, b = (c & 0x3F for c in data[i * 3:i * 3 + 3])
        out.append(((r << 2) | (r >> 4), (g << 2) | (g >> 4), (b << 2) | (b >> 4)))
    return out


def flat(rgb):
    """PIL putpalette 용 평탄한 리스트."""
    return [c for color in rgb for c in color]


def load(path):
    with open(path, "rb") as f:
        return vga6_to_rgb(f.read(PALETTE_BYTES))
