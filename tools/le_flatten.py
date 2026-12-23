#!/usr/bin/env python3
"""LE(Linear Executable, DOS/4GW) 실행 파일을 평면 메모리 이미지로 만든다.

각 객체를 링크 기준 주소(relocation base)에 놓고 재배치(fixup)를 적용한 뒤,
가장 낮은 객체 주소부터 가장 높은 객체 끝까지를 한 파일로 쓴다. 빈 곳과 BSS는 0이다.
Ghidra 등에서 "raw binary, x86 32비트, 기준 주소 = image_base"로 불러오면
원본이 메모리에 올라간 모습과 같은 주소로 분석할 수 있다.

출력
  <out>.bin   평면 이미지
  <out>.json  기준 주소, 엔트리, 객체 목록, 재배치 통계

사용법: python tools/le_flatten.py <입력.EXE> <출력 경로(확장자 제외)>
"""
import json
import struct
import sys


def u8(d, o): return d[o]
def u16(d, o): return struct.unpack_from("<H", d, o)[0]
def s16(d, o): return struct.unpack_from("<h", d, o)[0]
def u32(d, o): return struct.unpack_from("<I", d, o)[0]


class LeImage:
    def __init__(self, data):
        self.d = d = data
        if d[:2] != b"MZ":
            raise ValueError("MZ 헤더가 아니다")
        self.le = le = u32(d, 0x3C)
        if d[le:le + 2] != b"LE":
            raise ValueError("LE 헤더가 아니다")
        self.num_pages = u32(d, le + 0x14)
        self.eip_obj, self.eip = u32(d, le + 0x18), u32(d, le + 0x1C)
        self.esp_obj, self.esp = u32(d, le + 0x20), u32(d, le + 0x24)
        self.page_size = u32(d, le + 0x28)
        self.last_page_bytes = u32(d, le + 0x2C)
        self.obj_table = le + u32(d, le + 0x40)
        self.num_objects = u32(d, le + 0x44)
        self.page_map = le + u32(d, le + 0x48)
        self.fixup_pages = le + u32(d, le + 0x68)
        self.fixup_records = le + u32(d, le + 0x6C)
        self.data_pages = u32(d, le + 0x80)  # 파일 기준 절대 오프셋

        self.objects = []
        for i in range(self.num_objects):
            vsize, base, flags, map_index, map_count, _ = struct.unpack_from(
                "<6I", d, self.obj_table + i * 24)
            self.objects.append({
                "index": i + 1, "base": base, "size": vsize, "flags": flags,
                "first_page": map_index, "page_count": map_count,
            })

    def page_file_offset(self, page):  # page: 1부터
        e = self.page_map + (page - 1) * 4
        number = (self.d[e] << 16) | (self.d[e + 1] << 8) | self.d[e + 2]
        return self.data_pages + (number - 1) * self.page_size, number

    def page_length(self, number):
        return self.last_page_bytes if number == self.num_pages else self.page_size

    def flatten(self):
        lo = min(o["base"] for o in self.objects)
        hi = max(o["base"] + o["size"] for o in self.objects)
        img = bytearray(hi - lo)
        page_addr = {}
        for o in self.objects:
            for k in range(o["page_count"]):
                page = o["first_page"] + k
                off, number = self.page_file_offset(page)
                chunk = self.d[off:off + self.page_length(number)]
                addr = o["base"] + k * self.page_size
                limit = o["base"] + o["size"]
                chunk = chunk[:max(0, limit - addr)]
                img[addr - lo:addr - lo + len(chunk)] = chunk
                page_addr[page] = addr
        stats = self._apply_fixups(img, lo, page_addr)
        return lo, img, stats

    def _apply_fixups(self, img, lo, page_addr):
        d = self.d
        bases = {o["index"]: o["base"] for o in self.objects}
        stats = {}
        # 코드 객체를 가리키는 재배치 대상. 출처가 데이터 객체면 함수 포인터 테이블일 가능성이 높다.
        self.code_refs_from_code, self.code_refs_from_data = set(), set()
        code_ranges = [(o["base"], o["base"] + o["size"]) for o in self.objects if o["flags"] & 0x4]

        def in_code(a):
            return any(b <= a < e for b, e in code_ranges)

        def put(addr, fmt, value):
            o = addr - lo
            if 0 <= o and o + struct.calcsize(fmt) <= len(img):
                struct.pack_into(fmt, img, o, value)

        for page in range(1, self.num_pages + 1):
            start = self.fixup_records + u32(d, self.fixup_pages + (page - 1) * 4)
            end = self.fixup_records + u32(d, self.fixup_pages + page * 4)
            p = start
            while p < end:
                src, flags = d[p], d[p + 1]
                p += 2
                kind = src & 0x0F
                has_list = bool(src & 0x20)
                if flags & 0x03 != 0:
                    raise ValueError(f"내부 참조가 아닌 fixup (page {page}, flags {flags:#x})")
                if flags & 0x04:
                    raise ValueError(f"additive fixup 미지원 (page {page})")
                if has_list:
                    count = d[p]
                    p += 1
                else:
                    srcoffs = [s16(d, p)]
                    p += 2
                if flags & 0x40:
                    obj = u16(d, p)
                    p += 2
                else:
                    obj = d[p]
                    p += 1
                target_off = 0
                if kind != 0x02:  # 셀렉터 fixup 에는 오프셋이 없다
                    if flags & 0x10:
                        target_off = u32(d, p)
                        p += 4
                    else:
                        target_off = u16(d, p)
                        p += 2
                if has_list:
                    srcoffs = [s16(d, p + 2 * i) for i in range(count)]
                    p += 2 * count
                target = bases[obj] + target_off
                for so in srcoffs:
                    addr = page_addr[page] + so
                    if kind in (0x07, 0x08) and in_code(target):
                        (self.code_refs_from_code if in_code(addr) else self.code_refs_from_data).add(target)
                    if kind == 0x07:      # 32비트 오프셋
                        put(addr, "<I", target)
                    elif kind == 0x08:    # 32비트 자기 상대
                        put(addr, "<i", target - (addr + 4))
                    elif kind == 0x05:    # 16비트 오프셋
                        put(addr, "<H", target & 0xFFFF)
                    elif kind == 0x02:    # 16비트 셀렉터: 평면 모델이라 객체 번호를 남긴다
                        put(addr, "<H", obj)
                    elif kind == 0x06:    # 16:32 포인터
                        put(addr, "<I", target)
                        put(addr + 4, "<H", obj)
                    else:
                        raise ValueError(f"지원하지 않는 fixup 종류 {kind:#x} (page {page})")
                    stats[kind] = stats.get(kind, 0) + 1
        return {f"type_{k:#04x}": v for k, v in sorted(stats.items())}


def write_flat(exe_path, out_stem):
    """<out_stem>.bin 과 <out_stem>.json 을 쓰고 정보 사전과 두 경로를 돌려준다."""
    le = LeImage(open(exe_path, "rb").read())
    base, img, stats = le.flatten()
    obj = {o["index"]: o for o in le.objects}
    info = {
        "image_base": base,
        "image_size": len(img),
        "entry": obj[le.eip_obj]["base"] + le.eip,
        "initial_esp": obj[le.esp_obj]["base"] + le.esp,
        "objects": [
            {"index": o["index"], "base": o["base"], "size": o["size"],
             "executable": bool(o["flags"] & 0x4), "writable": bool(o["flags"] & 0x2)}
            for o in le.objects
        ],
        "fixups": stats,
        "code_refs_from_code": sorted(le.code_refs_from_code),
        "code_refs_from_data": sorted(le.code_refs_from_data),
    }
    bin_path, json_path = f"{out_stem}.bin", f"{out_stem}.json"
    with open(bin_path, "wb") as f:
        f.write(img)
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(info, f, indent=2)
    return info, bin_path, json_path


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    info, _, _ = write_flat(sys.argv[1], sys.argv[2])
    print(json.dumps(info, indent=2))


if __name__ == "__main__":
    main()
