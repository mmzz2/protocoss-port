#!/usr/bin/env python3
"""PROTOCOS.FNT 아카이브에서 실행 파일(PROTOCOS.EXE)을 풀어낸다.

원본 런처 AMOS.EXE(Borland C++, 디버그 심볼 포함)의 B_EXP.C / B_DECODE.C를
분석해 옮긴 것이다. docs/01-game-analysis.md 의 "실행 구조" 절 참고.

아카이브 엔트리 형식 (little-endian):
    u8   hdr       0이면 아카이브 끝
    u8   method    0 = 무압축, 그 외 = 정적 허프만 LZ (ar002 계열)
    u32  stamp     DOS 날짜/시간
    u32  packed    압축된 크기
    u32  original  원래 크기
    u8   namelen
    u8[] name      각 바이트 XOR 0x7F
    ...  data      packed 바이트

압축 방식은 Okumura ar002(-lh5-)와 구조가 같지만 위치 부호가
NP=17, PBIT=5 이다 (-lh7- 과 같은 값).

사용법: python tools/fnt_extract.py <PROTOCOS.FNT> <출력 폴더>
"""
import os
import struct
import sys

NC, NT, NP = 510, 19, 17
CBIT, TBIT, PBIT = 9, 5, 5


class _Bits:
    def __init__(self, data, pos):
        self.data, self.pos = data, pos
        self.buf = 0      # 16비트 창
        self.sub = 0      # 남은 바이트
        self.cnt = 0
        self.fill(16)

    def fill(self, n):
        self.buf = (self.buf << n) & 0xFFFF
        while n > self.cnt:
            n -= self.cnt
            self.buf |= (self.sub << n) & 0xFFFF
            self.sub = self.data[self.pos] if self.pos < len(self.data) else 0
            self.pos += 1
            self.cnt = 8
        self.cnt -= n
        self.buf |= self.sub >> self.cnt
        self.sub &= (1 << self.cnt) - 1

    def get(self, n):
        v = self.buf >> (16 - n)
        self.fill(n)
        return v


def _make_codes(lengths):
    """정준 허프만: (길이, 코드) -> 심볼."""
    codes, code = {}, 0
    for length in range(1, 17):
        for sym, l in enumerate(lengths):
            if l == length:
                codes[(length, code)] = sym
                code += 1
        code <<= 1
    return codes


class _Decoder:
    def __init__(self, data, pos):
        self.b = _Bits(data, pos)
        self.left = 0

    def _read_sym(self, codes, single):
        if single is not None:
            return single
        for length in range(1, 17):
            sym = codes.get((length, self.b.buf >> (16 - length)))
            if sym is not None:
                self.b.fill(length)
                return sym
        raise ValueError("잘못된 허프만 코드")

    def _read_pt(self, nn, nbit, special):
        b = self.b
        n = b.get(nbit)
        if n == 0:
            return None, b.get(nbit)
        lens = [0] * nn
        i = 0
        while i < n:
            c = b.buf >> 13
            if c == 7:
                mask = 1 << 12
                while mask & b.buf:
                    mask >>= 1
                    c += 1
            b.fill(c - 3 if c >= 7 else 3)
            lens[i] = c
            i += 1
            if i == special:
                i += b.get(2)
        return _make_codes(lens), None

    def _read_c(self, pt):
        b = self.b
        n = b.get(CBIT)
        if n == 0:
            return None, b.get(CBIT)
        lens = [0] * NC
        i = 0
        while i < n:
            c = self._read_sym(*pt)
            if c == 0:
                i += 1
            elif c == 1:
                i += b.get(4) + 3
            elif c == 2:
                i += b.get(CBIT) + 20
            else:
                lens[i] = c - 2
                i += 1
        return _make_codes(lens), None

    def run(self, size):
        out = bytearray()
        b = self.b
        while len(out) < size:
            if self.left == 0:
                self.left = b.get(16)
                pt = self._read_pt(NT, TBIT, 3)
                self.c = self._read_c(pt)
                self.p = self._read_pt(NP, PBIT, -1)
            self.left -= 1
            c = self._read_sym(*self.c)
            if c < 256:
                out.append(c)
                continue
            length = c - 253
            j = self._read_sym(*self.p)
            if j:
                j = (1 << (j - 1)) + b.get(j - 1)
            src = len(out) - j - 1
            for k in range(length):
                out.append(out[src + k])
        return bytes(out[:size])


def entries(data):
    pos = 0
    while pos < len(data) and data[pos]:
        method = data[pos + 1]
        _stamp, packed, original = struct.unpack_from("<III", data, pos + 2)
        namelen = data[pos + 14]
        name = bytes(c ^ 0x7F for c in data[pos + 15:pos + 15 + namelen]).decode("ascii")
        start = pos + 15 + namelen
        yield name, method, start, packed, original
        pos = start + packed


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    data = open(sys.argv[1], "rb").read()
    os.makedirs(sys.argv[2], exist_ok=True)
    for name, method, start, packed, original in entries(data):
        if method == 0:
            body = data[start:start + original]
        else:
            body = _Decoder(data, start).run(original)
        with open(os.path.join(sys.argv[2], name), "wb") as f:
            f.write(body)
        print(f"{name}: {packed} -> {len(body)} bytes (method {method})")


if __name__ == "__main__":
    main()
