#include "PsdCore.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <cmath>
#include <chrono>
#include <functional>

namespace psdx {

MemoryStream::MemoryStream(const uint8_t* data, size_t size) : data_(data), size_(size), pos_(0) {}

bool MemoryStream::seek(uint64_t absolute) {
    if (absolute > size_) return false;
    pos_ = absolute;
    return true;
}

bool MemoryStream::read(void* dst, size_t bytes) {
    if (!dst && bytes) return false;
    if (bytes > size_ - pos_) return false;
    if (bytes) std::memcpy(dst, data_ + pos_, bytes);
    pos_ += bytes;
    return true;
}

namespace {

bool readU8(ByteStream& s, uint8_t& v) { return s.read(&v, 1); }

bool readU16(ByteStream& s, uint16_t& v) {
    uint8_t b[2];
    if (!s.read(b, 2)) return false;
    v = static_cast<uint16_t>((uint16_t(b[0]) << 8) | b[1]);
    return true;
}

bool readU32(ByteStream& s, uint32_t& v) {
    uint8_t b[4];
    if (!s.read(b, 4)) return false;
    v = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | uint32_t(b[3]);
    return true;
}

bool readU64(ByteStream& s, uint64_t& v) {
    uint8_t b[8];
    if (!s.read(b, 8)) return false;
    v = (uint64_t(b[0]) << 56) | (uint64_t(b[1]) << 48) | (uint64_t(b[2]) << 40) | (uint64_t(b[3]) << 32) |
        (uint64_t(b[4]) << 24) | (uint64_t(b[5]) << 16) | (uint64_t(b[6]) << 8) | uint64_t(b[7]);
    return true;
}

bool addSafe(uint64_t a, uint64_t b, uint64_t& out) {
    if (b > std::numeric_limits<uint64_t>::max() - a) return false;
    out = a + b;
    return true;
}

DecodeStatus parseHeader(ByteStream& s, Header& h, std::string* detail) {
    if (!s.seek(0)) return DecodeStatus::IoError;
    char sig[4];
    if (!s.read(sig, 4)) return DecodeStatus::IoError;
    if (std::memcmp(sig, "8BPS", 4) != 0) {
        if (detail) *detail = "Firma 8BPS ausente";
        return DecodeStatus::Invalid;
    }
    if (!readU16(s, h.version)) return DecodeStatus::IoError;
    if (h.version != 1 && h.version != 2) {
        if (detail) *detail = "Versión PSD/PSB no soportada";
        return DecodeStatus::Unsupported;
    }
    uint8_t reserved[6];
    if (!s.read(reserved, sizeof(reserved))) return DecodeStatus::IoError;
    if (!readU16(s, h.channels) || !readU32(s, h.height) || !readU32(s, h.width) ||
        !readU16(s, h.depth) || !readU16(s, h.colorMode)) return DecodeStatus::IoError;

    if (h.channels == 0 || h.channels > 56 || h.width == 0 || h.height == 0) {
        if (detail) *detail = "Dimensiones/canales inválidos";
        return DecodeStatus::Invalid;
    }
    const uint32_t maxDim = h.version == 1 ? 30000u : 300000u;
    if (h.width > maxDim || h.height > maxDim) {
        if (detail) *detail = "Dimensiones fuera del límite PSD/PSB";
        return DecodeStatus::Invalid;
    }
    if (h.depth != 8 && h.depth != 16) {
        if (detail) *detail = "Solo profundidad 8/16 bits en fallback composite";
        // Header is still valid. Caller may still extract JPEG thumbnail.
    }
    return DecodeStatus::Ok;
}

struct Sections {
    Header h{};
    uint64_t resourcesStart{};
    uint64_t resourcesLength{};
    uint64_t layerMaskLengthField{};
    uint64_t imageDataStart{};
};

DecodeStatus locateSections(ByteStream& s, Sections& sec, std::string* detail) {
    DecodeStatus st = parseHeader(s, sec.h, detail);
    if (st != DecodeStatus::Ok) return st;

    uint32_t colorLen = 0;
    if (!readU32(s, colorLen)) return DecodeStatus::IoError;
    uint64_t pos = s.tell(), next = 0;
    if (!addSafe(pos, colorLen, next) || next > s.size() || !s.seek(next)) return DecodeStatus::Invalid;

    uint32_t resLen = 0;
    if (!readU32(s, resLen)) return DecodeStatus::IoError;
    sec.resourcesStart = s.tell();
    sec.resourcesLength = resLen;
    if (!addSafe(sec.resourcesStart, sec.resourcesLength, next) || next > s.size() || !s.seek(next)) return DecodeStatus::Invalid;

    sec.layerMaskLengthField = s.tell();
    uint64_t layerLen = 0;
    if (sec.h.version == 1) {
        uint32_t v = 0;
        if (!readU32(s, v)) return DecodeStatus::IoError;
        layerLen = v;
    } else {
        if (!readU64(s, layerLen)) return DecodeStatus::IoError;
    }
    pos = s.tell();
    if (!addSafe(pos, layerLen, next) || next > s.size() || !s.seek(next)) return DecodeStatus::Invalid;
    sec.imageDataStart = s.tell();
    return DecodeStatus::Ok;
}

DecodeStatus findEmbeddedJpeg(ByteStream& s, const Sections& sec, std::vector<uint8_t>* jpeg,
                              uint32_t* outW, uint32_t* outH, std::string* detail) {
    uint64_t end = 0;
    if (!addSafe(sec.resourcesStart, sec.resourcesLength, end) || end > s.size()) return DecodeStatus::Invalid;
    if (!s.seek(sec.resourcesStart)) return DecodeStatus::IoError;

    while (s.tell() + 12 <= end) {
        char sig[4];
        if (!s.read(sig, 4)) return DecodeStatus::IoError;
        if (std::memcmp(sig, "8BIM", 4) != 0 && std::memcmp(sig, "MeSa", 4) != 0) {
            if (detail) *detail = "Tabla de recursos PSD inválida";
            return DecodeStatus::Invalid;
        }
        uint16_t id = 0;
        if (!readU16(s, id)) return DecodeStatus::IoError;

        uint8_t nameLen = 0;
        if (!readU8(s, nameLen)) return DecodeStatus::IoError;
        uint64_t skipName = nameLen;
        if (s.tell() + skipName > end || !s.seek(s.tell() + skipName)) return DecodeStatus::Invalid;
        // Pascal string incl. length byte is padded to even byte count.
        if (((1u + nameLen) & 1u) != 0u) {
            if (s.tell() + 1 > end || !s.seek(s.tell() + 1)) return DecodeStatus::Invalid;
        }

        uint32_t dataSize = 0;
        if (!readU32(s, dataSize)) return DecodeStatus::IoError;
        uint64_t dataStart = s.tell();
        uint64_t dataEnd = 0;
        if (!addSafe(dataStart, dataSize, dataEnd) || dataEnd > end) return DecodeStatus::Invalid;

        if ((id == 1033 || id == 1036) && dataSize >= 28) {
            uint32_t format=0,w=0,h=0,widthBytes=0,totalSize=0,compressedSize=0;
            uint16_t bpp=0,planes=0;
            if (!readU32(s, format) || !readU32(s, w) || !readU32(s, h) || !readU32(s, widthBytes) ||
                !readU32(s, totalSize) || !readU32(s, compressedSize) || !readU16(s, bpp) || !readU16(s, planes)) {
                return DecodeStatus::IoError;
            }
            (void)widthBytes; (void)totalSize; (void)bpp; (void)planes;
            uint64_t payload = s.tell();
            uint64_t avail = dataEnd - payload;
            if (format == 1 && w > 0 && h > 0 && compressedSize > 0 && compressedSize <= avail && compressedSize <= 32u * 1024u * 1024u) {
                if (outW) *outW = w;
                if (outH) *outH = h;
                if (jpeg) {
                    jpeg->resize(compressedSize);
                    if (!s.read(jpeg->data(), compressedSize)) return DecodeStatus::IoError;
                }
                if (detail) *detail = id == 1036 ? "Thumbnail JPEG Photoshop 5+ (1036)" : "Thumbnail JPEG Photoshop 4 (1033)";
                return DecodeStatus::Ok;
            }
        }

        uint64_t paddedEnd = dataEnd + (dataSize & 1u);
        if (paddedEnd > end || !s.seek(paddedEnd)) return DecodeStatus::Invalid;
    }
    if (detail) *detail = "Sin thumbnail JPEG incrustado";
    return DecodeStatus::Unsupported;
}

bool decodePackBitsRow(const std::vector<uint8_t>& src, std::vector<uint8_t>& dst, size_t expected) {
    dst.clear();
    dst.reserve(expected);
    size_t i = 0;
    while (i < src.size() && dst.size() < expected) {
        int8_t n = static_cast<int8_t>(src[i++]);
        if (n >= 0) {
            size_t count = static_cast<size_t>(n) + 1;
            if (count > src.size() - i || count > expected - dst.size()) return false;
            dst.insert(dst.end(), src.begin() + static_cast<std::ptrdiff_t>(i), src.begin() + static_cast<std::ptrdiff_t>(i + count));
            i += count;
        } else if (n >= -127) {
            size_t count = static_cast<size_t>(1 - n);
            if (i >= src.size() || count > expected - dst.size()) return false;
            uint8_t v = src[i++];
            dst.insert(dst.end(), count, v);
        } else {
            // -128 is a no-op
        }
    }
    return dst.size() == expected;
}

// Minimal streaming DEFLATE decoder (RFC 1950/1951), derived from the structure of
// zlib's "puff". Output goes to a sink in chunks so a huge composite never has to be
// held in memory; the sink may return false to stop early.
class Inflater {
public:
    enum class Result { Done, Stopped, Error };
    using Source = std::function<int()>;
    using Sink = std::function<bool(const uint8_t*, size_t)>;

    Inflater(Source src, Sink sink) : src_(std::move(src)), sink_(std::move(sink)) { chunk_.reserve(kChunk + 300); }

    Result run() {
        try {
            int cmf = nextByte(), flg = nextByte();
            if ((cmf & 0x0F) != 8 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20)) return Result::Error;
            int last;
            do {
                last = static_cast<int>(bits(1));
                switch (bits(2)) {
                    case 0: stored(); break;
                    case 1: fixedBlock(); break;
                    case 2: dynamicBlock(); break;
                    default: return Result::Error;
                }
            } while (!last);
            return flush() ? Result::Done : Result::Stopped;
        } catch (const Stop&) { return Result::Stopped; }
        catch (const Fail&) { return Result::Error; }
    }

private:
    struct Fail {};
    struct Stop {};
    struct Huffman { uint16_t count[16]; uint16_t symbol[288]; };
    static constexpr size_t kChunk = 64 * 1024;
    static constexpr uint32_t kWindow = 32768;

    Source src_; Sink sink_;
    uint32_t bitBuf_{0}; int bitCnt_{0};
    uint8_t window_[kWindow]{}; uint32_t pos_{0};
    std::vector<uint8_t> chunk_;

    int nextByte() { int b = src_(); if (b < 0) throw Fail{}; return b; }
    uint32_t bits(int need) {
        uint32_t v = bitBuf_;
        while (bitCnt_ < need) { v |= static_cast<uint32_t>(nextByte()) << bitCnt_; bitCnt_ += 8; }
        bitBuf_ = v >> need; bitCnt_ -= need;
        return v & ((1u << need) - 1);
    }
    bool flush() {
        if (chunk_.empty()) return true;
        bool ok = sink_(chunk_.data(), chunk_.size());
        chunk_.clear();
        return ok;
    }
    void put(uint8_t b) {
        window_[pos_++ & (kWindow - 1)] = b;
        chunk_.push_back(b);
        if (chunk_.size() >= kChunk && !flush()) throw Stop{};
    }
    void stored() {
        bitBuf_ = 0; bitCnt_ = 0;
        uint32_t len = static_cast<uint32_t>(nextByte()); len |= static_cast<uint32_t>(nextByte()) << 8;
        uint32_t nlen = static_cast<uint32_t>(nextByte()); nlen |= static_cast<uint32_t>(nextByte()) << 8;
        if (len != (~nlen & 0xFFFFu)) throw Fail{};
        while (len--) put(static_cast<uint8_t>(nextByte()));
    }
    static int construct(Huffman& h, const uint16_t* length, int n) {
        for (int i = 0; i < 16; ++i) h.count[i] = 0;
        for (int s = 0; s < n; ++s) ++h.count[length[s]];
        if (h.count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) { left <<= 1; left -= h.count[len]; if (left < 0) return left; }
        uint16_t offs[16]; offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + h.count[len]);
        for (int s = 0; s < n; ++s) if (length[s]) h.symbol[offs[length[s]]++] = static_cast<uint16_t>(s);
        return left;
    }
    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= static_cast<int>(bits(1));
            int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count; first += count; first <<= 1; code <<= 1;
        }
        throw Fail{};
    }
    void codes(const Huffman& lc, const Huffman& dc) {
        static const uint16_t lbase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static const uint16_t lext[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static const uint16_t dbase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static const uint16_t dext[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        for (;;) {
            int sym = decode(lc);
            if (sym < 256) { put(static_cast<uint8_t>(sym)); continue; }
            if (sym == 256) return;
            sym -= 257;
            if (sym >= 29) throw Fail{};
            uint32_t len = lbase[sym] + bits(lext[sym]);
            int ds = decode(dc);
            if (ds >= 30) throw Fail{};
            uint32_t dist = dbase[ds] + bits(dext[ds]);
            if (dist > pos_ || dist > kWindow) throw Fail{};
            while (len--) put(window_[(pos_ - dist) & (kWindow - 1)]);
        }
    }
    void fixedBlock() {
        Huffman lc, dc; uint16_t lengths[288];
        int s = 0;
        for (; s < 144; ++s) lengths[s] = 8;
        for (; s < 256; ++s) lengths[s] = 9;
        for (; s < 280; ++s) lengths[s] = 7;
        for (; s < 288; ++s) lengths[s] = 8;
        construct(lc, lengths, 288);
        for (s = 0; s < 30; ++s) lengths[s] = 5;
        construct(dc, lengths, 30);
        codes(lc, dc);
    }
    void dynamicBlock() {
        static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
        int nlen = static_cast<int>(bits(5)) + 257, ndist = static_cast<int>(bits(5)) + 1, ncode = static_cast<int>(bits(4)) + 4;
        if (nlen > 286 || ndist > 30) throw Fail{};
        uint16_t lengths[320]{};
        for (int i = 0; i < ncode; ++i) lengths[order[i]] = static_cast<uint16_t>(bits(3));
        Huffman lencode;
        if (construct(lencode, lengths, 19) != 0) throw Fail{};
        int idx = 0;
        while (idx < nlen + ndist) {
            int sym = decode(lencode);
            if (sym < 16) { lengths[idx++] = static_cast<uint16_t>(sym); continue; }
            uint16_t len = 0; int rep;
            if (sym == 16) { if (idx == 0) throw Fail{}; len = lengths[idx - 1]; rep = 3 + static_cast<int>(bits(2)); }
            else if (sym == 17) rep = 3 + static_cast<int>(bits(3));
            else rep = 11 + static_cast<int>(bits(7));
            if (idx + rep > nlen + ndist) throw Fail{};
            while (rep--) lengths[idx++] = len;
        }
        if (lengths[256] == 0) throw Fail{};
        Huffman lc, dc;
        int err = construct(lc, lengths, nlen);
        if (err && (err < 0 || nlen - lc.count[0] != 1)) throw Fail{};
        err = construct(dc, lengths + nlen, ndist);
        if (err && (err < 0 || ndist - dc.count[0] != 1)) throw Fail{};
        codes(lc, dc);
    }
};

struct RowLayout {
    uint16_t compression{};
    uint64_t pixelDataStart{};
    std::vector<uint32_t> rleCounts;
    std::vector<uint64_t> rleOffsets;
};

DecodeStatus readRowLayout(ByteStream& s, const Sections& sec, RowLayout& layout, std::string* detail) {
    if (!s.seek(sec.imageDataStart)) return DecodeStatus::IoError;
    if (!readU16(s, layout.compression)) return DecodeStatus::IoError;
    if (layout.compression > 3) {
        if (detail) *detail = "Compresión composite desconocida";
        return DecodeStatus::Unsupported;
    }
    layout.pixelDataStart = s.tell();
    if (layout.compression == 0 || layout.compression >= 2) return DecodeStatus::Ok;

    uint64_t rows64 = uint64_t(sec.h.channels) * sec.h.height;
    if (rows64 > 4'000'000ull) return DecodeStatus::TooLarge;
    size_t rows = static_cast<size_t>(rows64);
    layout.rleCounts.resize(rows);
    for (size_t i = 0; i < rows; ++i) {
        if (sec.h.version == 1) {
            uint16_t n = 0; if (!readU16(s, n)) return DecodeStatus::IoError; layout.rleCounts[i] = n;
        } else {
            uint32_t n = 0; if (!readU32(s, n)) return DecodeStatus::IoError; layout.rleCounts[i] = n;
        }
    }
    layout.pixelDataStart = s.tell();
    layout.rleOffsets.resize(rows);
    uint64_t off = layout.pixelDataStart;
    for (size_t i = 0; i < rows; ++i) {
        layout.rleOffsets[i] = off;
        uint64_t next = 0;
        if (!addSafe(off, layout.rleCounts[i], next) || next > s.size()) return DecodeStatus::Invalid;
        off = next;
    }
    return DecodeStatus::Ok;
}

uint8_t mul255(uint8_t a, uint8_t b) {
    return static_cast<uint8_t>((uint32_t(a) * uint32_t(b) + 127u) / 255u);
}

} // namespace

InspectResult Inspect(ByteStream& stream) {
    InspectResult r;
    Sections sec;
    std::string detail;
    r.status = locateSections(stream, sec, &detail);
    r.header = sec.h;
    r.detail = detail;
    if (r.status != DecodeStatus::Ok) return r;
    uint32_t w=0,h=0;
    std::string jpegDetail;
    auto j = findEmbeddedJpeg(stream, sec, nullptr, &w, &h, &jpegDetail);
    r.hasEmbeddedJpeg = (j == DecodeStatus::Ok);
    r.embeddedJpegWidth = w;
    r.embeddedJpegHeight = h;
    if (stream.seek(sec.imageDataStart)) {
        uint16_t compression = 0xFFFF;
        if (readU16(stream, compression)) r.compositeCompression = compression;
    }
    r.detail = r.hasEmbeddedJpeg ? jpegDetail : "PSD/PSB válido; " + jpegDetail;
    return r;
}

DecodeStatus ExtractEmbeddedJpeg(ByteStream& stream, std::vector<uint8_t>& jpeg,
                                 uint32_t& width, uint32_t& height, std::string* detail) {
    jpeg.clear(); width = height = 0;
    Sections sec;
    DecodeStatus st = locateSections(stream, sec, detail);
    if (st != DecodeStatus::Ok) return st;
    return findEmbeddedJpeg(stream, sec, &jpeg, &width, &height, detail);
}

DecodeStatus DecodeCompositeThumbnail(ByteStream& stream, uint32_t maxEdge,
                                      ImageBGRA& out, std::string* detail) {
    out = {};
    if (maxEdge == 0) maxEdge = 256;
    maxEdge = std::min<uint32_t>(maxEdge, 2048);

    Sections sec;
    DecodeStatus st = locateSections(stream, sec, detail);
    if (st != DecodeStatus::Ok) return st;
    const Header& h = sec.h;
    if (h.depth != 8 && h.depth != 16) {
        if (detail) *detail = "Fallback composite: solo 8/16 bits";
        return DecodeStatus::Unsupported;
    }
    if (!(h.colorMode == 1 || h.colorMode == 3 || h.colorMode == 4)) {
        if (detail) *detail = "Fallback composite: modo de color no soportado (solo Gray/RGB/CMYK)";
        return DecodeStatus::Unsupported;
    }
    const uint16_t baseChannels = h.colorMode == 1 ? 1 : (h.colorMode == 3 ? 3 : 4);
    if (h.channels < baseChannels) {
        if (detail) *detail = "Número de canales insuficiente";
        return DecodeStatus::Invalid;
    }

    RowLayout layout;
    st = readRowLayout(stream, sec, layout, detail);
    if (st != DecodeStatus::Ok) return st;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    auto timedOut = [&]() { return std::chrono::steady_clock::now() > deadline; };

    const uint32_t srcW = h.width, srcH = h.height;
    const double scale = std::min(1.0, double(maxEdge) / double(std::max(srcW, srcH)));
    const uint32_t dstW = std::max<uint32_t>(1, static_cast<uint32_t>(std::floor(srcW * scale + 0.5)));
    const uint32_t dstH = std::max<uint32_t>(1, static_cast<uint32_t>(std::floor(srcH * scale + 0.5)));
    const uint64_t pixCount = uint64_t(dstW) * dstH;
    if (pixCount > 4'194'304ull) return DecodeStatus::TooLarge; // 2048^2

    const bool hasAlpha = h.channels > baseChannels;
    const uint16_t planes = static_cast<uint16_t>(baseChannels + (hasAlpha ? 1 : 0));
    const uint32_t bytesPerSample = h.depth / 8;
    const uint64_t rowBytes64 = uint64_t(srcW) * bytesPerSample;
    if (rowBytes64 > 1ull << 31) return DecodeStatus::TooLarge;
    const size_t rowBytes = static_cast<size_t>(rowBytes64);

    // Area-average downsampling: every destination pixel averages up to kTaps x kTaps evenly
    // spaced source samples inside its footprint. Avoids nearest-neighbour aliasing while
    // keeping I/O bounded on huge PSBs. Tables map source rows/columns to their destination.
    constexpr uint32_t kTaps = 4;
    std::vector<int32_t> rowDst(srcH, -1);
    std::vector<uint32_t> cntY(dstH), cntX(dstW);
    for (uint32_t dy = 0; dy < dstH; ++dy) {
        uint32_t a = static_cast<uint32_t>((uint64_t(dy) * srcH) / dstH);
        uint32_t b = std::max(a + 1, static_cast<uint32_t>((uint64_t(dy + 1) * srcH) / dstH));
        uint32_t n = std::min(b - a, kTaps);
        cntY[dy] = n;
        for (uint32_t k = 0; k < n; ++k) rowDst[std::min(srcH - 1, a + (k * (b - a)) / n)] = static_cast<int32_t>(dy);
    }
    std::vector<std::pair<uint32_t, uint32_t>> cols; // (source x, destination x)
    for (uint32_t dx = 0; dx < dstW; ++dx) {
        uint32_t a = static_cast<uint32_t>((uint64_t(dx) * srcW) / dstW);
        uint32_t b = std::max(a + 1, static_cast<uint32_t>((uint64_t(dx + 1) * srcW) / dstW));
        uint32_t n = std::min(b - a, kTaps);
        cntX[dx] = n;
        for (uint32_t k = 0; k < n; ++k) cols.emplace_back(std::min(srcW - 1, a + (k * (b - a)) / n), dx);
    }
    // rowDst overwrites on collisions (tiny sources); recount the real taps per row.
    std::fill(cntY.begin(), cntY.end(), 0u);
    for (uint32_t y = 0; y < srcH; ++y) if (rowDst[y] >= 0) ++cntY[rowDst[y]];

    std::vector<std::vector<uint32_t>> acc(planes, std::vector<uint32_t>(static_cast<size_t>(pixCount), 0u));
    auto accumulate = [&](uint16_t plane, uint32_t y, const uint8_t* row) {
        const int32_t dy = rowDst[y];
        if (dy < 0) return;
        uint32_t* dst = acc[plane].data() + size_t(dy) * dstW;
        if (h.depth == 16) {
            for (const auto& c : cols) dst[c.second] += (uint32_t(row[size_t(c.first) * 2]) << 8) | row[size_t(c.first) * 2 + 1];
        } else {
            for (const auto& c : cols) dst[c.second] += row[c.first];
        }
    };

    std::vector<uint8_t> row(rowBytes), compressed, unpacked;
    if (layout.compression <= 1) {
        for (uint16_t c = 0; c < planes; ++c) {
            for (uint32_t y = 0; y < srcH; ++y) {
                if (rowDst[y] < 0) continue;
                if ((y & 63u) == 0 && timedOut()) { if (detail) *detail = "Tiempo agotado decodificando el composite"; return DecodeStatus::TooLarge; }
                bool ok;
                if (layout.compression == 0) {
                    uint64_t planeBytes = uint64_t(rowBytes) * srcH;
                    uint64_t off = layout.pixelDataStart + uint64_t(c) * planeBytes + uint64_t(y) * rowBytes;
                    ok = off <= stream.size() && rowBytes <= stream.size() - off && stream.seek(off) && stream.read(row.data(), rowBytes);
                } else {
                    size_t idx = static_cast<size_t>(uint64_t(c) * srcH + y);
                    ok = idx < layout.rleCounts.size();
                    if (ok) {
                        uint32_t count = layout.rleCounts[idx];
                        compressed.resize(count);
                        ok = stream.seek(layout.rleOffsets[idx]) && (!count || stream.read(compressed.data(), count)) &&
                             decodePackBitsRow(compressed, unpacked, rowBytes);
                        if (ok) std::copy(unpacked.begin(), unpacked.end(), row.begin());
                    }
                }
                if (!ok) { if (detail) *detail = "No se pudo leer/descomprimir una fila composite"; return DecodeStatus::IoError; }
                accumulate(c, y, row.data());
            }
        }
    } else {
        // ZIP / ZIP with prediction: one zlib stream with every plane back to back.
        if (!stream.seek(layout.pixelDataStart)) return DecodeStatus::IoError;
        std::vector<uint8_t> inbuf(64 * 1024);
        size_t inPos = 0, inLen = 0;
        auto src = [&]() -> int {
            if (inPos == inLen) {
                uint64_t left = stream.size() - stream.tell();
                if (!left) return -1;
                inLen = static_cast<size_t>(std::min<uint64_t>(left, inbuf.size()));
                if (!stream.read(inbuf.data(), inLen)) return -1;
                inPos = 0;
            }
            return inbuf[inPos++];
        };
        size_t filled = 0; uint16_t plane = 0; uint32_t y = 0;
        bool timeout = false;
        auto sink = [&](const uint8_t* data, size_t n) -> bool {
            while (n) {
                size_t take = std::min(n, rowBytes - filled);
                std::memcpy(row.data() + filled, data, take);
                filled += take; data += take; n -= take;
                if (filled < rowBytes) continue;
                filled = 0;
                if (rowDst[y] >= 0) {
                    if (layout.compression == 3) {
                        if (h.depth == 16) {
                            for (uint32_t x = 1; x < srcW; ++x) {
                                uint32_t prev = (uint32_t(row[size_t(x - 1) * 2]) << 8) | row[size_t(x - 1) * 2 + 1];
                                uint32_t cur = (uint32_t(row[size_t(x) * 2]) << 8) | row[size_t(x) * 2 + 1];
                                cur = (cur + prev) & 0xFFFFu;
                                row[size_t(x) * 2] = static_cast<uint8_t>(cur >> 8);
                                row[size_t(x) * 2 + 1] = static_cast<uint8_t>(cur);
                            }
                        } else {
                            for (uint32_t x = 1; x < srcW; ++x) row[x] = static_cast<uint8_t>(row[x] + row[x - 1]);
                        }
                    }
                    accumulate(plane, y, row.data());
                } else if (layout.compression == 3) {
                    // Prediction is cumulative per row only; skipped rows need no state.
                }
                if ((y & 63u) == 0 && timedOut()) { timeout = true; return false; }
                if (++y == srcH) { y = 0; if (++plane == planes) return false; }
            }
            return true;
        };
        Inflater inf(src, sink);
        auto r = inf.run();
        if (timeout) { if (detail) *detail = "Tiempo agotado decodificando el composite"; return DecodeStatus::TooLarge; }
        if (r == Inflater::Result::Error || plane < planes) {
            if (detail) *detail = "Flujo ZIP del composite dañado o incompleto";
            return DecodeStatus::Invalid;
        }
    }

    out.width = dstW;
    out.height = dstH;
    out.hasAlpha = hasAlpha;
    out.pixels.assign(static_cast<size_t>(pixCount) * 4, 255);
    for (uint32_t dy = 0; dy < dstH; ++dy) {
        for (uint32_t dx = 0; dx < dstW; ++dx) {
            const size_t i = size_t(dy) * dstW + dx;
            const uint32_t n = std::max<uint32_t>(1, cntY[dy] * cntX[dx]);
            auto avg = [&](uint16_t p) -> uint8_t {
                uint32_t v = (acc[p][i] + n / 2) / n;
                return h.depth == 16 ? static_cast<uint8_t>((v * 255u + 32767u) / 65535u) : static_cast<uint8_t>(v);
            };
            uint8_t r, g, b, a = hasAlpha ? avg(baseChannels) : 255;
            if (h.colorMode == 1) {
                r = g = b = avg(0);
            } else if (h.colorMode == 3) {
                r = avg(0); g = avg(1); b = avg(2);
            } else { // CMYK: practical conversion, not color-managed. PSD stores 255 = no ink.
                uint8_t k = avg(3);
                r = mul255(avg(0), k); g = mul255(avg(1), k); b = mul255(avg(2), k);
            }
            const size_t dp = i * 4;
            out.pixels[dp + 0] = b; out.pixels[dp + 1] = g; out.pixels[dp + 2] = r; out.pixels[dp + 3] = a;
        }
    }

    if (detail) *detail = layout.compression == 0 ? "Composite RAW decodificado" :
                          layout.compression == 1 ? "Composite RLE decodificado" :
                          layout.compression == 2 ? "Composite ZIP decodificado" : "Composite ZIP Prediction decodificado";
    return DecodeStatus::Ok;
}

const char* StatusText(DecodeStatus s) {
    switch (s) {
        case DecodeStatus::Ok: return "Ok";
        case DecodeStatus::Unsupported: return "Unsupported";
        case DecodeStatus::Invalid: return "Invalid";
        case DecodeStatus::IoError: return "IoError";
        case DecodeStatus::TooLarge: return "TooLarge";
    }
    return "Unknown";
}

} // namespace psdx
