#include "core/formats/image_bank.h"

#include <algorithm>

#include "core/formats/bytes.h"

namespace protocoss::formats {

std::optional<ImageBank> ImageBank::FromCounted(std::vector<std::uint8_t> file) {
    if (file.size() < 8) {
        return std::nullopt;
    }
    const std::size_t n = ReadU32(file, 0);
    const std::size_t header = 8 + 4 * n;
    if (header > file.size()) {
        return std::nullopt;
    }
    const std::size_t size = ReadU32(file, 4 + 4 * n);
    if (header + size > file.size()) {
        return std::nullopt;
    }
    ImageBank bank;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t b = header + ReadU32(file, 4 + 4 * i);
        const std::size_t e = i + 1 < n ? header + ReadU32(file, 8 + 4 * i) : header + size;
        if (b > e || e > file.size()) {
            return std::nullopt;
        }
        bank.begin_.push_back(b);
        bank.end_.push_back(e);
    }
    bank.data_ = std::move(file);
    return bank;
}

std::optional<ImageBank> ImageBank::FromSet(std::vector<std::uint8_t> file, std::size_t count) {
    const std::size_t header = 4 * count;
    if (file.size() < header) {
        return std::nullopt;
    }
    ImageBank bank;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t b = header + ReadU32(file, 4 * i);
        const std::size_t e = i + 1 < count ? header + ReadU32(file, 4 * (i + 1)) : file.size();
        if (b > e || e > file.size()) {
            return std::nullopt;
        }
        bank.begin_.push_back(b);
        bank.end_.push_back(e);
    }
    bank.data_ = std::move(file);
    return bank;
}

std::optional<ImageBank> ImageBank::FromSingle(std::vector<std::uint8_t> file) {
    if (file.size() < 4 || 4 + static_cast<std::size_t>(ReadU32(file, 0)) > file.size()) {
        return std::nullopt;
    }
    ImageBank bank;
    bank.begin_.push_back(4);
    bank.end_.push_back(4 + ReadU32(file, 0));
    bank.data_ = std::move(file);
    return bank;
}

std::optional<Bitmap> DecodePlanar(const std::uint8_t* data, std::size_t size, bool headered,
                                   std::size_t* consumed) {
    struct Span {
        int x, y, count;
        std::size_t at;
    };
    std::size_t p = 0;
    int declared_w = 0, declared_h = 0;
    if (headered) {
        if (size < 4) {
            return std::nullopt;
        }
        declared_w = data[0] | (data[1] << 8);
        declared_h = data[2] | (data[3] << 8);
        p = 4;
    }
    std::vector<Span> spans;
    for (int plane = 0; plane < 4; ++plane) {
        if (p >= size) {
            return std::nullopt;
        }
        const int columns = data[p++];
        if (columns == 0) {
            break;
        }
        for (int c = 0; c < columns; ++c) {
            if (p >= size) {
                return std::nullopt;
            }
            const int n = data[p++];
            if (n == 0) {
                return std::nullopt;
            }
            int y = 0;
            for (int s = 0; s < n; ++s) {
                if (p + 2 > size) {
                    return std::nullopt;
                }
                y += data[p];
                const int count = data[p + 1];
                p += 2;
                if (p + count > size) {
                    return std::nullopt;
                }
                spans.push_back({plane + 4 * c, y, count, p});
                p += count;
                y += count;
            }
        }
    }
    Bitmap bmp;
    for (const Span& s : spans) {
        bmp.width = std::max(bmp.width, s.x + 1);
        bmp.height = std::max(bmp.height, s.y + s.count);
    }
    if (headered) {
        if (bmp.width > declared_w || bmp.height > declared_h) {
            return std::nullopt;
        }
        bmp.width = declared_w;
        bmp.height = declared_h;
    }
    bmp.pixels.assign(static_cast<std::size_t>(bmp.width) * bmp.height, std::uint8_t{0});
    bmp.opaque.assign(bmp.pixels.size(), std::uint8_t{0});
    for (const Span& s : spans) {
        for (int i = 0; i < s.count; ++i) {
            const std::size_t o = static_cast<std::size_t>(s.y + i) * bmp.width + s.x;
            bmp.pixels[o] = data[s.at + i];
            bmp.opaque[o] = 1;
        }
    }
    if (consumed) {
        *consumed = p;
    }
    return bmp;
}

}  // namespace protocoss::formats
