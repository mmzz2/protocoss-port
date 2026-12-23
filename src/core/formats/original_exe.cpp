#include "core/formats/original_exe.h"

#include <algorithm>
#include <array>

#include "core/formats/bytes.h"

namespace protocoss::formats {

namespace {

// 정적 허프만 LZ (Okumura ar002 구조, NP=17, PBIT=5). 근거: AMOS.EXE B_DECODE.C
constexpr int kNC = 510, kNT = 19, kNP = 17, kCBIT = 9, kTBIT = 5, kPBIT = 5;

class BitReader {
public:
    BitReader(const std::vector<std::uint8_t>& d, std::size_t pos) : d_(d), pos_(pos) { Fill(16); }
    std::uint16_t buf() const { return buf_; }
    void Fill(int n) {
        buf_ = static_cast<std::uint16_t>(buf_ << n);
        while (n > count_) {
            n -= count_;
            buf_ |= static_cast<std::uint16_t>(sub_ << n);
            sub_ = pos_ < d_.size() ? d_[pos_] : 0;
            ++pos_;
            count_ = 8;
        }
        count_ -= n;
        buf_ |= static_cast<std::uint16_t>(sub_ >> count_);
        sub_ &= static_cast<std::uint8_t>((1 << count_) - 1);
    }
    int Get(int n) {
        const int v = buf_ >> (16 - n);
        Fill(n);
        return v;
    }

private:
    const std::vector<std::uint8_t>& d_;
    std::size_t pos_;
    std::uint16_t buf_ = 0;
    std::uint8_t sub_ = 0;
    int count_ = 0;
};

// 정준 허프만 표. 길이 L 의 코드는 first[L] 부터 count[L] 개이고, 기호는 길이·기호 순으로 symbols 에 있다.
struct Table {
    std::array<int, 17> first{}, count{}, offset{};
    std::vector<int> symbols;
    int single = -1;
};

Table MakeTable(const std::vector<int>& lengths) {
    Table t;
    for (int len : lengths) {
        if (len > 0 && len <= 16) ++t.count[static_cast<std::size_t>(len)];
    }
    int code = 0, index = 0;
    for (int len = 1; len <= 16; ++len) {
        t.first[static_cast<std::size_t>(len)] = code;
        t.offset[static_cast<std::size_t>(len)] = index;
        for (int sym = 0; sym < static_cast<int>(lengths.size()); ++sym) {
            if (lengths[static_cast<std::size_t>(sym)] == len) {
                t.symbols.push_back(sym);
            }
        }
        code = (code + t.count[static_cast<std::size_t>(len)]) << 1;
        index += t.count[static_cast<std::size_t>(len)];
    }
    return t;
}

std::optional<int> ReadSymbol(BitReader& b, const Table& t) {
    if (t.single >= 0) {
        return t.single;
    }
    for (int len = 1; len <= 16; ++len) {
        const int code = b.buf() >> (16 - len);
        const int k = code - t.first[static_cast<std::size_t>(len)];
        if (k >= 0 && k < t.count[static_cast<std::size_t>(len)]) {
            b.Fill(len);
            return t.symbols[static_cast<std::size_t>(t.offset[static_cast<std::size_t>(len)] + k)];
        }
    }
    return std::nullopt;
}

Table ReadPtLengths(BitReader& b, int nn, int nbit, int special) {
    Table t;
    const int n = b.Get(nbit);
    if (n == 0) {
        t.single = b.Get(nbit);
        return t;
    }
    std::vector<int> lengths(static_cast<std::size_t>(std::max(nn, n)), 0);
    for (int i = 0; i < n;) {
        int c = b.buf() >> 13;
        if (c == 7) {
            for (int mask = 1 << 12; mask & b.buf(); mask >>= 1) {
                ++c;
            }
        }
        b.Fill(c >= 7 ? c - 3 : 3);
        lengths[static_cast<std::size_t>(i++)] = c;
        if (i == special) {
            i += b.Get(2);
        }
    }
    lengths.resize(static_cast<std::size_t>(nn));
    return MakeTable(lengths);
}

std::optional<Table> ReadCLengths(BitReader& b, const Table& pt) {
    Table t;
    const int n = b.Get(kCBIT);
    if (n == 0) {
        t.single = b.Get(kCBIT);
        return t;
    }
    std::vector<int> lengths(kNC, 0);
    for (int i = 0; i < n && i < kNC;) {
        auto c = ReadSymbol(b, pt);
        if (!c) {
            return std::nullopt;
        }
        if (*c == 0) {
            i += 1;
        } else if (*c == 1) {
            i += b.Get(4) + 3;
        } else if (*c == 2) {
            i += b.Get(kCBIT) + 20;
        } else {
            lengths[static_cast<std::size_t>(i++)] = *c - 2;
        }
    }
    return MakeTable(lengths);
}

std::optional<std::vector<std::uint8_t>> Decode(const std::vector<std::uint8_t>& d, std::size_t pos, std::size_t size) {
    BitReader b(d, pos);
    std::vector<std::uint8_t> out;
    out.reserve(size);
    int left = 0;
    Table c_table, p_table;
    while (out.size() < size) {
        if (left == 0) {
            left = b.Get(16);
            const Table pt = ReadPtLengths(b, kNT, kTBIT, 3);
            auto ct = ReadCLengths(b, pt);
            if (!ct) {
                return std::nullopt;
            }
            c_table = std::move(*ct);
            p_table = ReadPtLengths(b, kNP, kPBIT, -1);
        }
        --left;
        auto c = ReadSymbol(b, c_table);
        if (!c) {
            return std::nullopt;
        }
        if (*c < 256) {
            out.push_back(static_cast<std::uint8_t>(*c));
            continue;
        }
        const int length = *c - 253;
        auto j = ReadSymbol(b, p_table);
        if (!j) {
            return std::nullopt;
        }
        int dist = *j;
        if (dist) {
            dist = (1 << (dist - 1)) + b.Get(dist - 1);
        }
        if (static_cast<std::size_t>(dist) + 1 > out.size()) {
            return std::nullopt;
        }
        const std::size_t src = out.size() - static_cast<std::size_t>(dist) - 1;
        for (int k = 0; k < length; ++k) {
            out.push_back(out[src + static_cast<std::size_t>(k)]);
        }
    }
    out.resize(size);
    return out;
}

std::string Upper(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

}  // namespace

std::optional<std::vector<std::uint8_t>> ExtractArchiveEntry(const std::vector<std::uint8_t>& a, const std::string& name) {
    std::size_t pos = 0;
    while (pos + 15 <= a.size() && a[pos] != 0) {
        const int method = a[pos + 1];
        const std::uint32_t packed = ReadU32(a, pos + 6);
        const std::uint32_t original = ReadU32(a, pos + 10);
        const int namelen = a[pos + 14];
        std::string entry;
        for (int i = 0; i < namelen && pos + 15 + static_cast<std::size_t>(i) < a.size(); ++i) {
            entry += static_cast<char>(a[pos + 15 + static_cast<std::size_t>(i)] ^ 0x7F);
        }
        const std::size_t start = pos + 15 + static_cast<std::size_t>(namelen);
        if (start + packed > a.size()) {
            return std::nullopt;
        }
        if (Upper(entry) == Upper(name)) {
            if (method == 0) {
                return std::vector<std::uint8_t>(a.begin() + static_cast<std::ptrdiff_t>(start),
                                                 a.begin() + static_cast<std::ptrdiff_t>(start + original));
            }
            return Decode(a, start, original);
        }
        pos = start + packed;
    }
    return std::nullopt;
}

std::optional<LeImage> LeImage::Parse(std::vector<std::uint8_t> exe) {
    if (exe.size() < 0x40 || exe[0] != 'M' || exe[1] != 'Z') {
        return std::nullopt;
    }
    const std::uint32_t le = ReadU32(exe, 0x3C);
    if (le + 0x84 > exe.size() || exe[le] != 'L' || exe[le + 1] != 'E') {
        return std::nullopt;
    }
    LeImage img;
    img.page_count_ = ReadU32(exe, le + 0x14);
    img.page_size_ = ReadU32(exe, le + 0x28);
    img.last_page_ = ReadU32(exe, le + 0x2C);
    const std::uint32_t obj_table = le + ReadU32(exe, le + 0x40);
    const std::uint32_t objects = ReadU32(exe, le + 0x44);
    img.page_map_ = le + ReadU32(exe, le + 0x48);
    img.data_pages_ = ReadU32(exe, le + 0x80);
    for (std::uint32_t i = 0; i < objects; ++i) {
        const std::size_t o = obj_table + 24 * i;
        if (o + 24 > exe.size()) {
            return std::nullopt;
        }
        img.objects_.push_back({ReadU32(exe, o + 4), ReadU32(exe, o), ReadU32(exe, o + 12), ReadU32(exe, o + 16)});
    }
    img.exe_ = std::move(exe);
    return img;
}

std::optional<std::uint8_t> LeImage::Byte(std::uint32_t addr) const {
    for (const Object& o : objects_) {
        if (addr < o.base || addr >= o.base + o.size) {
            continue;
        }
        const std::uint32_t rel = addr - o.base;
        const std::uint32_t k = rel / page_size_;
        if (k >= o.page_count) {
            return std::nullopt;
        }
        const std::size_t e = page_map_ + (o.first_page + k - 1) * 4;
        if (e + 3 > exe_.size()) {
            return std::nullopt;
        }
        const std::uint32_t number = (exe_[e] << 16) | (exe_[e + 1] << 8) | exe_[e + 2];
        const std::uint32_t length = number == page_count_ ? last_page_ : page_size_;
        if (rel % page_size_ >= length) {
            return std::nullopt;
        }
        const std::size_t at = data_pages_ + static_cast<std::size_t>(number - 1) * page_size_ + rel % page_size_;
        if (at >= exe_.size()) {
            return std::nullopt;
        }
        return exe_[at];
    }
    return std::nullopt;
}

std::string LeImage::String(std::uint32_t addr, std::size_t max) const {
    std::string s;
    for (std::size_t i = 0; i < max; ++i) {
        auto b = Byte(addr + static_cast<std::uint32_t>(i));
        if (!b || *b == 0) {
            break;
        }
        s += static_cast<char>(*b);
    }
    return s;
}

}  // namespace protocoss::formats
