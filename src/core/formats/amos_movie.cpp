#include "core/formats/amos_movie.h"

#include <algorithm>
#include <cstring>

#include "core/formats/bytes.h"

namespace protocoss::formats {

namespace {
constexpr std::size_t kFirstFrame = 0x29;
}

std::optional<AmosMovie> AmosMovie::Parse(std::vector<std::uint8_t> file) {
    if (file.size() < kFirstFrame || std::memcmp(file.data() + 0x1A, "AMOS MOVE FILE", 14) != 0) {
        return std::nullopt;
    }
    AmosMovie m;
    m.frames_ = ReadU16(file, 4);
    m.width_ = ReadU16(file, 6);
    m.height_ = ReadU16(file, 8);
    m.speed_ = ReadU16(file, 0x0A);
    if (m.width_ <= 0 || m.height_ <= 0 || m.width_ > 1024 || m.height_ > 1024) {
        return std::nullopt;
    }
    m.file_ = std::move(file);
    m.pos_ = kFirstFrame;
    return m;
}

bool AmosMovie::NextFrame(std::uint8_t* pixels, std::array<std::uint8_t, 768>& palette, bool& palette_changed) {
    palette_changed = false;
    if (produced_ >= frames_ || pos_ + 16 > file_.size()) {
        return false;
    }
    const std::size_t start = pos_;
    const std::size_t size = ReadU32(file_, start);
    const int chunks = ReadU16(file_, start + 6);
    if (size < 16 || start + size > file_.size()) {
        return false;
    }
    std::size_t at = start + 16;
    for (int c = 0; c < chunks && at + 6 <= start + size; ++c) {
        const std::size_t csize = ReadU32(file_, at);
        const int type = ReadU16(file_, at + 4);
        if (csize < 6 || at + csize > start + size) {
            break;
        }
        Chunk(type, file_.data() + at + 6, file_.data() + at + csize, pixels, palette, palette_changed);
        at += csize;
    }
    pos_ = start + size;
    ++produced_;
    return true;
}

void AmosMovie::Chunk(int type, const std::uint8_t* p, const std::uint8_t* end, std::uint8_t* pixels,
                      std::array<std::uint8_t, 768>& palette, bool& palette_changed) const {
    const int w = width_;
    const int h = height_;
    const auto row = [&](int y) { return pixels + static_cast<std::ptrdiff_t>(y) * w; };
    const auto put = [&](int x, int y, std::uint8_t v) {
        if (x >= 0 && x < w && y >= 0 && y < h) row(y)[x] = v;
    };
    switch (type) {
        case 4:     // COLOR_256 (0~255, 원본은 4로 나눈다)
        case 11: {  // COLOR_64
            if (p + 2 > end) return;
            int packets = ReadU16(p);
            p += 2;
            int color = 0;
            while (packets-- > 0 && p + 2 <= end) {
                color += p[0];
                int count = p[1] == 0 ? 256 : p[1];
                p += 2;
                for (; count > 0 && p + 3 <= end; --count, ++color, p += 3) {
                    if (color < 256) {
                        for (int k = 0; k < 3; ++k) {
                            palette[static_cast<std::size_t>(color * 3 + k)] = static_cast<std::uint8_t>(type == 4 ? p[k] >> 2 : p[k] & 0x3F);
                        }
                    }
                }
            }
            palette_changed = true;
            return;
        }
        case 7: {  // DELTA_FLC (SS2)
            if (p + 2 > end) return;
            int lines = static_cast<std::int16_t>(ReadU16(p));
            p += 2;
            int y = 0;
            while (lines > 0 && p + 2 <= end) {
                int op = static_cast<std::int16_t>(ReadU16(p));
                p += 2;
                if (op < 0) {
                    if (op & 0x4000) {
                        y -= op;  // 줄 건너뛰기
                        continue;
                    }
                    put(w - 1, y, static_cast<std::uint8_t>(op & 0xFF));  // 줄 끝 바이트
                    if (p + 2 > end) return;
                    op = static_cast<std::int16_t>(ReadU16(p));
                    p += 2;
                }
                int x = 0;
                for (; op > 0 && p + 2 <= end; --op) {
                    x += p[0];
                    const int count = static_cast<std::int8_t>(p[1]);
                    p += 2;
                    if (count >= 0) {
                        for (int k = 0; k < count * 2 && p < end; ++k) put(x++, y, *p++);
                    } else {
                        if (p + 2 > end) return;
                        for (int k = 0; k < -count; ++k) {
                            put(x++, y, p[0]);
                            put(x++, y, p[1]);
                        }
                        p += 2;
                    }
                }
                ++y;
                --lines;
            }
            return;
        }
        case 12: {  // DELTA_FLI (LC): 바이트를 그대로 (원본은 반복 패킷이 없다)
            if (p + 4 > end) return;
            int y = ReadU16(p);
            int lines = static_cast<std::int16_t>(ReadU16(p + 2));
            p += 4;
            for (; lines > 0 && p < end; --lines, ++y) {
                int packets = *p++;
                int x = 0;
                for (; packets > 0 && p + 2 <= end; --packets) {
                    x += p[0];
                    const int count = p[1];
                    p += 2;
                    for (int k = 0; k < count && p < end; ++k) put(x++, y, *p++);
                }
            }
            return;
        }
        case 13:  // BLACK
            std::fill(pixels, pixels + static_cast<std::ptrdiff_t>(w) * h, 0);
            return;
        case 15: {  // BYTE_RUN: 줄마다 패킷 수 바이트 (쓰지 않는다), 양수 = 반복, 음수 = 그대로
            for (int y = 0; y < h && p < end; ++y) {
                ++p;
                int x = 0;
                while (x < w && p < end) {
                    const int count = static_cast<std::int8_t>(*p++);
                    if (count > 0) {
                        if (p >= end) return;
                        for (int k = 0; k < count; ++k) put(x++, y, *p);
                        ++p;
                    } else {
                        for (int k = 0; k < -count && p < end; ++k) put(x++, y, *p++);
                    }
                }
            }
            return;
        }
        case 16:  // COPY
            for (int y = 0; y < h && p + w <= end; ++y, p += w) {
                std::copy_n(p, w, row(y));
            }
            return;
        default:
            return;
    }
}

}  // namespace protocoss::formats
