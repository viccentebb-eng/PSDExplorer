#pragma once
#include "PsdCore.h"
#include <windows.h>
#include <cstdint>
#include <vector>

HRESULT DecodeJpegToHBitmap(const std::vector<uint8_t>& jpeg, UINT maxEdge, HBITMAP* bitmap,
                            uint16_t orientation = 1);
HRESULT ImageToHBitmap(const psdx::ImageBGRA& image, HBITMAP* bitmap);

// Renders a PSD/PSB stream to a bitmap no larger than edge x edge. The embedded Photoshop
// preview (tiny, ~160 px) is used only when it covers the requested size; otherwise the
// full-resolution composite is decoded, with the embedded preview as a last resort.
HRESULT RenderPsdToHBitmap(psdx::ByteStream& stream, UINT edge, HBITMAP* bitmap, bool* hasAlpha = nullptr);

// Entry point for every supported file: camera RAW (by its TIFF header) or PSD/PSB.
HRESULT RenderFileToHBitmap(psdx::ByteStream& stream, UINT edge, HBITMAP* bitmap, bool* hasAlpha = nullptr);
