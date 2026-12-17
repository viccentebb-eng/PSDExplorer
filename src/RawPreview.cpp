#include "RawPreview.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

namespace psdx {
namespace {

constexpr uint64_t kMaxJpegBytes = 64ull * 1024 * 1024;
constexpr size_t kMaxIfds = 32;
constexpr uint32_t kMinUsefulEdge = 320; // the ~160 px EXIF thumbnail is blurry and letterboxed

class TiffWalker {
public:
    explicit TiffWalker(ByteStream& stream) : s_(stream) {}

    RawInfo Run() {
        uint8_t h[8];
        if (!At(0, h, sizeof(h))) return std::move(info_);
        if (h[0] == 'I' && h[1] == 'I') little_ = true;
        else if (h[0] == 'M' && h[1] == 'M') little_ = false;
        else return std::move(info_);
        if (U16(h + 2) != 42) return std::move(info_);
        info_.tiff = true;

        std::vector<uint32_t> pending{U32(h + 4)};
        const uint32_t first = pending[0];
        std::set<uint32_t> seen;
        while (!pending.empty() && seen.size() < kMaxIfds) {
            const uint32_t offset = pending.back();
            pending.pop_back();
            if (offset && seen.insert(offset).second) ReadIfd(offset, offset == first, pending);
        }
        return std::move(info_);
    }

private:
    bool At(uint64_t offset, void* dst, size_t bytes) {
        return offset <= s_.size() && bytes <= s_.size() - offset && s_.seek(offset) && s_.read(dst, bytes);
    }
    uint16_t U16(const uint8_t* p) const {
        return static_cast<uint16_t>(little_ ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1]);
    }
    uint32_t U32(const uint8_t* p) const {
        return little_ ? uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24)
                       : (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    // First value of a SHORT or LONG entry that fits inline.
    uint32_t Value(const uint8_t* entry) const { return U16(entry + 2) == 3 ? U16(entry + 8) : U32(entry + 8); }

    void ReadIfd(uint32_t offset, bool first, std::vector<uint32_t>& pending) {
        uint8_t n[2];
        if (!At(offset, n, 2)) return;
        const size_t count = U16(n);
        std::vector<uint8_t> table(count * 12);
        if (!count || !At(uint64_t(offset) + 2, table.data(), table.size())) return;

        uint32_t compression = 0, jpegAt = 0, jpegLen = 0, stripAt = 0, stripLen = 0;
        std::vector<uint32_t> subs;
        for (size_t i = 0; i < count; ++i) {
            const uint8_t* e = table.data() + i * 12;
            const uint32_t items = U32(e + 4);
            switch (U16(e)) {
                case 0x0103: compression = Value(e); break;
                case 0x0110: if (first) info_.model = ReadText(e, items); break;
                case 0x0111: if (items == 1) stripAt = Value(e); break;
                case 0x0112:
                    if (first && Value(e) >= 1 && Value(e) <= 8) info_.orientation = static_cast<uint16_t>(Value(e));
                    break;
                case 0x0117: if (items == 1) stripLen = Value(e); break;
                case 0x014A: ReadOffsets(e, items, subs); break;
                case 0x0201: jpegAt = Value(e); break;
                case 0x0202: jpegLen = Value(e); break;
                default: break;
            }
        }
        AddPreview(jpegAt, jpegLen);
        if (compression == 6 || compression == 7) AddPreview(stripAt, stripLen);

        uint8_t next[4];
        if (At(uint64_t(offset) + 2 + table.size(), next, 4)) pending.push_back(U32(next));
        pending.insert(pending.end(), subs.begin(), subs.end());
    }

    std::string ReadText(const uint8_t* entry, uint32_t items) {
        char buf[64]{};
        const size_t bytes = std::min<size_t>(items, sizeof(buf) - 1);
        if (items <= 4) std::memcpy(buf, entry + 8, bytes);
        else if (!At(U32(entry + 8), buf, bytes)) return {};
        return buf;
    }

    void ReadOffsets(const uint8_t* entry, uint32_t items, std::vector<uint32_t>& out) {
        if (items == 1) { out.push_back(U32(entry + 8)); return; }
        std::vector<uint8_t> raw(size_t(std::min<uint32_t>(items, kMaxIfds)) * 4);
        if (raw.empty() || !At(U32(entry + 8), raw.data(), raw.size())) return;
        for (size_t i = 0; i < raw.size(); i += 4) out.push_back(U32(raw.data() + i));
    }

    void AddPreview(uint64_t offset, uint64_t length) {
        if (!offset || length < 4 || length > kMaxJpegBytes || offset >= s_.size() || length > s_.size() - offset) return;
        for (const auto& p : info_.previews) if (p.offset == offset) return;
        RawPreview p{offset, length, 0, 0};
        if (ReadJpegSize(p)) info_.previews.push_back(p);
    }

    // Accepts only JPEGs that Windows can show: the sensor data of CR2 and DNG is also
    // stored as JPEG, but lossless (SOF3) or with more than 8 bits.
    bool ReadJpegSize(RawPreview& p) {
        uint8_t b[10];
        if (!At(p.offset, b, 2) || b[0] != 0xFF || b[1] != 0xD8) return false;
        const uint64_t end = p.offset + p.length;
        for (uint64_t at = p.offset + 2; at + 9 <= end;) {
            if (!At(at, b, 9) || b[0] != 0xFF) return false;
            const uint8_t marker = b[1];
            if (marker == 0xFF) { ++at; continue; } // fill byte
            if (marker >= 0xC0 && marker <= 0xC2) {
                p.height = (uint32_t(b[5]) << 8) | b[6];
                p.width = (uint32_t(b[7]) << 8) | b[8];
                return b[4] == 8 && p.width && p.height;
            }
            if (marker == 0xC3 || (marker >= 0xC5 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC) ||
                marker == 0xD9 || marker == 0xDA) return false;
            const uint32_t segment = (uint32_t(b[2]) << 8) | b[3];
            if (segment < 2) return false;
            at += 2 + segment;
        }
        return false;
    }

    ByteStream& s_;
    bool little_{true};
    RawInfo info_;
};

} // namespace

RawInfo InspectRaw(ByteStream& stream) { return TiffWalker(stream).Run(); }

const RawPreview* ChooseRawPreview(const RawInfo& info, uint32_t edge) {
    edge = std::max(edge, kMinUsefulEdge);
    const RawPreview* covering = nullptr;
    const RawPreview* largest = nullptr;
    auto side = [](const RawPreview* p) { return std::max(p->width, p->height); };
    for (const auto& p : info.previews) {
        if (side(&p) >= edge && (!covering || side(&p) < side(covering))) covering = &p;
        if (!largest || side(&p) > side(largest)) largest = &p;
    }
    return covering ? covering : largest;
}

bool ReadRawPreview(ByteStream& stream, const RawPreview& preview, std::vector<uint8_t>& jpeg) {
    jpeg.resize(static_cast<size_t>(preview.length));
    return stream.seek(preview.offset) && stream.read(jpeg.data(), jpeg.size());
}

void ApplyOrientation(ImageBGRA& image, uint16_t orientation) {
    if (orientation < 2 || orientation > 8) return;
    const uint32_t w = image.width, h = image.height;
    if (image.pixels.size() < size_t(w) * h * 4) return;
    const bool swap = orientation >= 5;
    ImageBGRA out;
    out.width = swap ? h : w;
    out.height = swap ? w : h;
    out.hasAlpha = image.hasAlpha;
    out.pixels.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < out.height; ++y) {
        for (uint32_t x = 0; x < out.width; ++x) {
            uint32_t sx = swap ? y : x, sy = swap ? x : y;
            if (orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8) sx = w - 1 - sx;
            if (orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7) sy = h - 1 - sy;
            std::memcpy(&out.pixels[(size_t(y) * out.width + x) * 4], &image.pixels[(size_t(sy) * w + sx) * 4], 4);
        }
    }
    image = std::move(out);
}

} // namespace psdx
