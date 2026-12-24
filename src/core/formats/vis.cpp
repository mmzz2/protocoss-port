#include "core/formats/vis.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "core/formats/bytes.h"

namespace protocoss::formats {

namespace {

constexpr std::size_t kHeaderBytes = 0x307;  // u16, u16, "VIS", 팔레트 768

enum class FrameResult { kOk, kTruncated, kOverrun };

// 원본 프레임 디코더 (PROTOCOS.EXE 0x0002C748) 와 같은 동작.
FrameResult DecodeFrame(const std::uint8_t* s, std::size_t end, std::size_t& p, std::uint8_t* screen) {
    std::size_t o = 0;
    auto need = [&](std::size_t n) { return p + n <= end; };
    auto room = [&](std::size_t n) { return o + n <= Vis::kScreenBytes; };
    while (true) {
        if (!need(1)) {
            return FrameResult::kTruncated;
        }
        const std::uint8_t op = s[p++];
        if (op == 0x80) {
            if (!need(2)) {
                return FrameResult::kTruncated;
            }
            const std::uint16_t w = ReadU16(s + p);
            p += 2;
            if (w == 0) {
                return FrameResult::kOk;
            }
            const std::size_t count = w & 0x3FFF;
            if (!(w & 0x8000)) {
                o += w & 0x7FFF;
            } else if (!(w & 0x4000)) {
                if (!need(count)) {
                    return FrameResult::kTruncated;
                }
                if (!room(count)) {
                    return FrameResult::kOverrun;
                }
                std::memcpy(screen + o, s + p, count);
                o += count;
                p += count;
            } else {
                if (!need(1)) {
                    return FrameResult::kTruncated;
                }
                if (!room(count)) {
                    return FrameResult::kOverrun;
                }
                std::memset(screen + o, s[p], count);
                o += count;
                p += 1;
            }
        } else if (op == 0) {
            if (!need(2)) {
                return FrameResult::kTruncated;
            }
            const std::size_t count = s[p];
            if (!room(count)) {
                return FrameResult::kOverrun;
            }
            std::memset(screen + o, s[p + 1], count);
            o += count;
            p += 2;
        } else if (op < 0x80) {
            if (!need(op)) {
                return FrameResult::kTruncated;
            }
            if (!room(op)) {
                return FrameResult::kOverrun;
            }
            std::memcpy(screen + o, s + p, op);
            o += op;
            p += op;
        } else {
            o += op & 0x7F;
        }
    }
}

}  // namespace

std::optional<Vis> Vis::Parse(std::vector<std::uint8_t> file) {
    if (file.size() < kHeaderBytes || std::memcmp(file.data() + 4, "VIS", 3) != 0) {
        return std::nullopt;
    }
    Vis v;
    v.block_count_ = ReadU16(file, 0);
    v.frame_count_ = ReadU16(file, 2);
    const std::size_t offsets_at = kHeaderBytes + 6 * static_cast<std::size_t>(v.block_count_);
    if (offsets_at + 4 * static_cast<std::size_t>(v.block_count_) > file.size()) {
        return std::nullopt;
    }
    // 블록이 파일 안에서 재생 순서대로 놓여 있지 않을 수 있다 (#0.VIS). 원본은 프레임 번호로 블록을
    // 찾으므로 (0x0002C400), 블록 정보의 첫 프레임 번호 순으로 늘어놓는다.
    std::vector<std::pair<std::uint16_t, std::uint32_t>> blocks;
    for (int b = 0; b < v.block_count_; ++b) {
        const std::uint32_t o = ReadU32(file, offsets_at + 4 * b);
        if (o + 6 > file.size()) {
            return std::nullopt;
        }
        blocks.emplace_back(ReadU16(file, kHeaderBytes + 6 * static_cast<std::size_t>(b)), o);
    }
    std::stable_sort(blocks.begin(), blocks.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [first, o] : blocks) {
        v.block_offsets_.push_back(o);
    }
    v.file_ = std::move(file);
    v.Rewind();
    return v;
}

void Vis::Rewind() {
    block_ = 0;
    produced_ = 0;
    frames_in_block_ = 0;
    frame_in_block_ = 0;
    truncated_ = false;
    if (block_count_ > 0) {
        LoadBlock(0);
    }
}

bool Vis::LoadBlock(std::size_t index) {
    const std::size_t o = block_offsets_[index];
    frames_in_block_ = ReadU16(file_, o + 2);
    const std::size_t size = ReadU16(file_, o + 4);
    sizes_at_ = o + 6;
    stream_at_ = sizes_at_ + 2 * static_cast<std::size_t>(frames_in_block_);
    stream_end_ = std::min(file_.size(), stream_at_ + size);
    cursor_ = stream_at_;
    frame_in_block_ = 0;
    block_ = index;
    return stream_at_ <= file_.size();
}

bool Vis::NextFrame(std::uint8_t* screen) {
    while (frame_in_block_ >= frames_in_block_) {
        if (block_ + 1 >= static_cast<std::size_t>(block_count_)) {
            return false;
        }
        LoadBlock(block_ + 1);
    }
    if (produced_ >= frame_count_) {
        return false;
    }
    const std::uint16_t size = ReadU16(file_, sizes_at_ + 2 * frame_in_block_);
    if (size != 0) {
        std::size_t p = cursor_ + 4;
        const FrameResult r = DecodeFrame(file_.data(), stream_end_, p, screen);
        if (r == FrameResult::kOk) {
            cursor_ = p;
        } else {
            truncated_ = true;
            cursor_ = stream_end_;
        }
    }
    ++frame_in_block_;
    ++produced_;
    return true;
}

std::optional<Panorama> DecodePanorama(const std::vector<std::uint8_t>& file) {
    constexpr std::size_t kStripBytes = 8 * Vis::kHeight;
    if (file.size() <= 768 || (file.size() - 768) % kStripBytes != 0) {
        return std::nullopt;
    }
    const std::size_t body = file.size() - 768;
    const std::size_t strips = body / kStripBytes;
    Panorama pano;
    pano.width = static_cast<int>(strips * 8);
    pano.pixels.assign(static_cast<std::size_t>(pano.width) * Vis::kHeight, std::uint8_t{0});
    for (std::size_t s = 0; s < strips; ++s) {
        const std::uint8_t* strip = file.data() + s * kStripBytes;
        for (std::size_t i = 0; i < kStripBytes; ++i) {
            const std::size_t plane = i / (2 * Vis::kHeight);
            const std::size_t rest = i % (2 * Vis::kHeight);
            const std::size_t row = rest / 2;
            const std::size_t k = rest % 2;
            pano.pixels[row * pano.width + s * 8 + plane + 4 * k] = strip[i];
        }
    }
    std::copy(file.begin() + body, file.end(), pano.palette.begin());
    return pano;
}

}  // namespace protocoss::formats
