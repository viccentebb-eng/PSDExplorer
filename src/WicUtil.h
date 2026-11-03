#pragma once
#include "PsdCore.h"
#include <windows.h>
#include <cstdint>
#include <vector>

HRESULT DecodeJpegToHBitmap(const std::vector<uint8_t>& jpeg, UINT maxEdge, HBITMAP* bitmap,
                            UINT* outWidth = nullptr, UINT* outHeight = nullptr);
HRESULT ImageToHBitmap(const psdx::ImageBGRA& image, HBITMAP* bitmap);

// Renders a PSD/PSB stream to a bitmap no larger than edge x edge. The embedded Photoshop
// preview (tiny, ~160 px) is used only when it covers the requested size; otherwise the
// full-resolution composite is decoded, with the embedded preview as a last resort.
HRESULT RenderPsdToHBitmap(psdx::ByteStream& stream, UINT edge, HBITMAP* bitmap, bool* hasAlpha = nullptr);
