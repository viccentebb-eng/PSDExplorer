#pragma once
#include "PsdCore.h"

namespace psdx {

// Camera RAW files built on TIFF (ARW, NEF, CR2, DNG) carry one or more finished JPEGs
// made by the camera. Showing those is fast and needs no sensor decoding.
struct RawPreview {
    uint64_t offset{};
    uint64_t length{};
    uint32_t width{};
    uint32_t height{};
};

struct RawInfo {
    bool tiff{};                 // the file starts with a TIFF header
    uint16_t orientation{1};     // EXIF orientation, 1..8
    std::string model;
    std::vector<RawPreview> previews;
};

RawInfo InspectRaw(ByteStream& stream);

// Smallest preview that covers edge; the largest one when none does. nullptr when empty.
const RawPreview* ChooseRawPreview(const RawInfo& info, uint32_t edge);

bool ReadRawPreview(ByteStream& stream, const RawPreview& preview, std::vector<uint8_t>& jpeg);

// Turns the pixels upright according to an EXIF orientation value.
void ApplyOrientation(ImageBGRA& image, uint16_t orientation);

} // namespace psdx
