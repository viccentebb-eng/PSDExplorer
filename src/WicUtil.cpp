#include "WicUtil.h"
#include "RawPreview.h"
#include <wincodec.h>
#include <objidl.h>
#include <algorithm>
#include <vector>
#include <cmath>
#include <string>

namespace {

template<class T> void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

HRESULT PixelsToDib(const uint8_t* pixels, UINT w, UINT h, UINT stride, HBITMAP* bitmap) {
    if (!pixels || !w || !h || !bitmap) return E_INVALIDARG;
    *bitmap = nullptr;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(w);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(h); // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hb = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hb || !bits) return HRESULT_FROM_WIN32(GetLastError());
    for (UINT y = 0; y < h; ++y) {
        memcpy(static_cast<uint8_t*>(bits) + size_t(y) * w * 4,
               pixels + size_t(y) * stride, size_t(w) * 4);
    }
    *bitmap = hb;
    return S_OK;
}

}

HRESULT ImageToHBitmap(const psdx::ImageBGRA& image, HBITMAP* bitmap) {
    if (image.pixels.size() < size_t(image.width) * image.height * 4) return E_INVALIDARG;
    HRESULT hr = PixelsToDib(image.pixels.data(), image.width, image.height, image.width * 4, bitmap);
    if (SUCCEEDED(hr) && image.hasAlpha && *bitmap) {
        // Explorer composites ARGB thumbnails as premultiplied alpha.
        BITMAP bm{};
        if (GetObjectW(*bitmap, sizeof(bm), &bm) && bm.bmBits) {
            auto* p = static_cast<uint8_t*>(bm.bmBits);
            const size_t n = size_t(image.width) * image.height;
            for (size_t i = 0; i < n; ++i, p += 4) {
                const uint32_t a = p[3];
                p[0] = static_cast<uint8_t>((p[0] * a + 127) / 255);
                p[1] = static_cast<uint8_t>((p[1] * a + 127) / 255);
                p[2] = static_cast<uint8_t>((p[2] * a + 127) / 255);
            }
        }
    }
    return hr;
}

HRESULT DecodeJpegToHBitmap(const std::vector<uint8_t>& jpeg, UINT maxEdge, HBITMAP* bitmap,
                            uint16_t orientation) {
    if (bitmap) *bitmap = nullptr;
    if (!bitmap || jpeg.empty()) return E_INVALIDARG;
    if (maxEdge == 0) maxEdge = 256;
    maxEdge = std::min<UINT>(maxEdge, 4096);

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool uninit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) hr = S_OK;
    if (FAILED(hr)) return hr;

    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapSource* source = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* converter = nullptr;
    IStream* mem = nullptr;
    HGLOBAL hg = nullptr;

    do {
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory));
        if (FAILED(hr)) break;

        hg = GlobalAlloc(GMEM_MOVEABLE, jpeg.size());
        if (!hg) { hr = E_OUTOFMEMORY; break; }
        void* p = GlobalLock(hg);
        if (!p) { hr = HRESULT_FROM_WIN32(GetLastError()); break; }
        memcpy(p, jpeg.data(), jpeg.size());
        GlobalUnlock(hg);
        hr = CreateStreamOnHGlobal(hg, TRUE, &mem); // stream owns hg
        if (FAILED(hr)) break;
        hg = nullptr;

        hr = factory->CreateDecoderFromStream(mem, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        if (FAILED(hr)) break;
        hr = decoder->GetFrame(0, &frame);
        if (FAILED(hr)) break;

        UINT sw=0, sh=0;
        hr = frame->GetSize(&sw,&sh);
        if (FAILED(hr) || !sw || !sh) { if (SUCCEEDED(hr)) hr = E_FAIL; break; }
        UINT dw=sw, dh=sh;
        if (std::max(sw,sh) > maxEdge) {
            double scale = double(maxEdge) / double(std::max(sw,sh));
            dw = std::max<UINT>(1, static_cast<UINT>(std::lround(sw*scale)));
            dh = std::max<UINT>(1, static_cast<UINT>(std::lround(sh*scale)));
            hr = factory->CreateBitmapScaler(&scaler);
            if (FAILED(hr)) break;
            hr = scaler->Initialize(frame, dw, dh, WICBitmapInterpolationModeFant);
            if (FAILED(hr)) break;
            source = scaler; source->AddRef();
        } else {
            source = frame; source->AddRef();
        }

        hr = factory->CreateFormatConverter(&converter);
        if (FAILED(hr)) break;
        hr = converter->Initialize(source, GUID_WICPixelFormat32bppBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom);
        if (FAILED(hr)) break;
        const UINT stride = dw * 4;
        psdx::ImageBGRA image;
        image.width = dw;
        image.height = dh;
        image.pixels.resize(size_t(stride) * dh);
        hr = converter->CopyPixels(nullptr, stride, static_cast<UINT>(image.pixels.size()), image.pixels.data());
        if (FAILED(hr)) break;
        psdx::ApplyOrientation(image, orientation);
        hr = ImageToHBitmap(image, bitmap);
    } while(false);

    SafeRelease(converter); SafeRelease(source); SafeRelease(scaler); SafeRelease(frame);
    SafeRelease(decoder); SafeRelease(mem); SafeRelease(factory);
    if (hg) GlobalFree(hg);
    if (uninit) CoUninitialize();
    return hr;
}

HRESULT RenderPsdToHBitmap(psdx::ByteStream& stream, UINT edge, HBITMAP* bitmap, bool* hasAlpha) {
    if (!bitmap) return E_POINTER;
    *bitmap = nullptr;
    if (hasAlpha) *hasAlpha = false;
    edge = std::min<UINT>(std::max<UINT>(edge, 1), 2048);

    std::vector<uint8_t> jpeg;
    uint32_t jw = 0, jh = 0;
    std::string detail;
    const bool haveJpeg = psdx::ExtractEmbeddedJpeg(stream, jpeg, jw, jh, &detail) == psdx::DecodeStatus::Ok && !jpeg.empty();

    if (haveJpeg && std::max(jw, jh) >= edge && SUCCEEDED(DecodeJpegToHBitmap(jpeg, edge, bitmap))) return S_OK;

    if (stream.seek(0)) {
        psdx::ImageBGRA image;
        if (psdx::DecodeCompositeThumbnail(stream, edge, image, &detail) == psdx::DecodeStatus::Ok &&
            SUCCEEDED(ImageToHBitmap(image, bitmap))) {
            if (hasAlpha) *hasAlpha = image.hasAlpha;
            return S_OK;
        }
    }
    if (haveJpeg && SUCCEEDED(DecodeJpegToHBitmap(jpeg, edge, bitmap))) return S_OK;
    return E_FAIL;
}

HRESULT RenderFileToHBitmap(psdx::ByteStream& stream, UINT edge, HBITMAP* bitmap, bool* hasAlpha) {
    if (!bitmap) return E_POINTER;
    const psdx::RawInfo raw = psdx::InspectRaw(stream);
    if (!raw.tiff) return stream.seek(0) ? RenderPsdToHBitmap(stream, edge, bitmap, hasAlpha) : E_FAIL;

    *bitmap = nullptr;
    if (hasAlpha) *hasAlpha = false;
    const psdx::RawPreview* preview = psdx::ChooseRawPreview(raw, edge);
    std::vector<uint8_t> jpeg;
    if (!preview || !psdx::ReadRawPreview(stream, *preview, jpeg)) return E_FAIL;
    return DecodeJpegToHBitmap(jpeg, edge, bitmap, raw.orientation);
}
