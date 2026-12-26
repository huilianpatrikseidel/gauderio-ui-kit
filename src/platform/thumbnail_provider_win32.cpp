#if defined(_WIN32)

#include "thumbnail_provider_internal.hpp"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <propvarutil.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace gauderio::ui::thumb_detail {

namespace {

std::wstring utf8ToWideNative(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    for (auto& ch : w) {
        if (ch == L'/') ch = L'\\';
    }
    return w;
}

class ComScope {
public:
    ComScope() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        owns_ = SUCCEEDED(hr);
        usable_ = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
    }
    ~ComScope() {
        if (owns_) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    [[nodiscard]] bool usable() const noexcept { return usable_; }

private:
    bool owns_{false};
    bool usable_{false};
};

class MfScope {
public:
    MfScope() { ok_ = SUCCEEDED(MFStartup(MF_VERSION)); }
    ~MfScope() { if (ok_) MFShutdown(); }
    MfScope(const MfScope&) = delete;
    MfScope& operator=(const MfScope&) = delete;
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_{false};
};

RgbaImage hbitmapToRgba(HBITMAP hbm) {
    if (!hbm) return {};
    BITMAP bm{};
    if (!GetObjectW(hbm, sizeof(BITMAP), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return {};

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = -bm.bmHeight; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<uint8_t> bgra(static_cast<size_t>(bm.bmWidth) * static_cast<size_t>(bm.bmHeight) * 4u);
    HDC hdc = GetDC(nullptr);
    const int lines = GetDIBits(hdc, hbm, 0, static_cast<UINT>(bm.bmHeight),
                                bgra.data(), &bmi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, hdc);
    if (lines == 0) return {};

    RgbaImage img;
    img.width = bm.bmWidth;
    img.height = bm.bmHeight;
    img.rgba.resize(bgra.size());

    bool any_alpha = false;
    for (size_t i = 0; i < bgra.size(); i += 4) {
        if (bgra[i + 3] != 0) { any_alpha = true; break; }
    }
    for (size_t i = 0; i < bgra.size(); i += 4) {
        img.rgba[i + 0] = bgra[i + 2];
        img.rgba[i + 1] = bgra[i + 1];
        img.rgba[i + 2] = bgra[i + 0];
        img.rgba[i + 3] = any_alpha ? bgra[i + 3] : 255u;
    }
    return img;
}

RgbaImage wicDecodeThumbnail(const std::wstring& wpath, std::string_view utf8_path,
                             int32_t max_w, int32_t max_h) {
    ComScope com;
    if (!com.usable()) return {};

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) return {};

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        factory->Release();
        return {};
    }

    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) {
        decoder->Release();
        factory->Release();
        return {};
    }

    UINT src_w = 0, src_h = 0;
    frame->GetSize(&src_w, &src_h);
    if (src_w == 0 || src_h == 0) {
        frame->Release();
        decoder->Release();
        factory->Release();
        return {};
    }

    const double scale = std::min(1.0, std::min(static_cast<double>(max_w) / src_w,
                                                static_cast<double>(max_h) / src_h));
    const UINT dst_w = std::max<UINT>(1u, static_cast<UINT>(std::lround(src_w * scale)));
    const UINT dst_h = std::max<UINT>(1u, static_cast<UINT>(std::lround(src_h * scale)));

    IWICBitmapSource* source = frame;
    source->AddRef();

    IWICBitmapScaler* scaler = nullptr;
    if (dst_w < src_w || dst_h < src_h) {
        if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && scaler) {
            if (SUCCEEDED(scaler->Initialize(source, dst_w, dst_h, WICBitmapInterpolationModeFant))) {
                source->Release();
                source = scaler;
                scaler = nullptr;
            } else {
                scaler->Release();
            }
        }
    }

    IWICFormatConverter* conv = nullptr;
    RgbaImage img;
    if (SUCCEEDED(factory->CreateFormatConverter(&conv)) && conv) {
        if (SUCCEEDED(conv->Initialize(source, GUID_WICPixelFormat32bppRGBA,
                                       WICBitmapDitherTypeNone, nullptr, 0.0,
                                       WICBitmapPaletteTypeCustom))) {
            UINT out_w = 0, out_h = 0;
            conv->GetSize(&out_w, &out_h);
            if (out_w > 0 && out_h > 0) {
                img.width = static_cast<int32_t>(out_w);
                img.height = static_cast<int32_t>(out_h);
                img.rgba.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u);
                if (FAILED(conv->CopyPixels(nullptr, out_w * 4u,
                                            static_cast<UINT>(img.rgba.size()),
                                            img.rgba.data()))) {
                    img = {};
                }
            }
        }
        conv->Release();
    }

    source->Release();
    frame->Release();
    decoder->Release();
    factory->Release();

    if (img.valid()) {
        const int orient = SystemThumbnailProvider::readExifOrientationFromFile(utf8_path);
        if (orient != 1) img = img.oriented(orient);
    }
    return img;
}

RgbaImage shellThumbnailOnly(const std::wstring& wpath, int32_t max_w, int32_t max_h) {
    ComScope com;
    if (!com.usable()) return {};

    IShellItemImageFactory* factory = nullptr;
    HRESULT hr = SHCreateItemFromParsingName(wpath.c_str(), nullptr,
                                             IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) return {};

    const SIZE requested = {max_w, max_h};
    HBITMAP bitmap = nullptr;
    // STRICT: SIIGBF_THUMBNAILONLY — never fall back to blurry Explorer file-type icons!
    hr = factory->GetImage(requested,
                           static_cast<SIIGBF>(SIIGBF_BIGGERSIZEOK | SIIGBF_THUMBNAILONLY),
                           &bitmap);
    factory->Release();
    if (FAILED(hr) || !bitmap) return {};

    RgbaImage img = hbitmapToRgba(bitmap);
    DeleteObject(bitmap);
    return img;
}

RgbaImage wmfVideoThumbnail(const std::wstring& wpath, int32_t max_w, int32_t max_h) {
    ComScope com;
    if (!com.usable()) return {};
    MfScope mf;
    if (!mf.ok()) return {};

    IMFAttributes* attrs = nullptr;
    HRESULT hr = MFCreateAttributes(&attrs, 1);
    if (FAILED(hr) || !attrs) return {};
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

    IMFSourceReader* reader = nullptr;
    hr = MFCreateSourceReaderFromURL(wpath.c_str(), attrs, &reader);
    attrs->Release();
    if (FAILED(hr) || !reader) return {};

    IMFMediaType* media_type = nullptr;
    hr = MFCreateMediaType(&media_type);
    if (FAILED(hr) || !media_type) {
        reader->Release();
        return {};
    }
    media_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    media_type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, media_type);
    media_type->Release();
    if (FAILED(hr)) {
        reader->Release();
        return {};
    }

    UINT32 width = 0, height = 0;
    IMFMediaType* cur_type = nullptr;
    if (SUCCEEDED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur_type)) && cur_type) {
        MFGetAttributeSize(cur_type, MF_MT_FRAME_SIZE, &width, &height);
        cur_type->Release();
    }
    if (width == 0 || height == 0) {
        reader->Release();
        return {};
    }

    // Representative frame seek: min(1.0s, 10% of duration) in 100ns units, with fallback to 0s.
    LONGLONG seek_100ns = 0;
    PROPVARIANT dur_var;
    PropVariantInit(&dur_var);
    if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &dur_var))) {
        if (dur_var.vt == VT_UI8 && dur_var.uhVal.QuadPart > 0) {
            const LONGLONG ten_pct = static_cast<LONGLONG>(dur_var.uhVal.QuadPart / 10ull);
            seek_100ns = std::min<LONGLONG>(10000000ll, ten_pct);
        }
        PropVariantClear(&dur_var);
    }

    auto readFrameAt = [&](LONGLONG pos_100ns) -> RgbaImage {
        if (pos_100ns > 0) {
            PROPVARIANT pos_var;
            PropVariantInit(&pos_var);
            pos_var.vt = VT_I8;
            pos_var.hVal.QuadPart = pos_100ns;
            reader->SetCurrentPosition(GUID_NULL, pos_var);
            PropVariantClear(&pos_var);
        }
        DWORD stream_idx = 0, flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        const HRESULT rhr = reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                               &stream_idx, &flags, &ts, &sample);
        RgbaImage out;
        if (SUCCEEDED(rhr) && sample) {
            IMFMediaBuffer* buffer = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && buffer) {
                BYTE* data = nullptr;
                DWORD max_len = 0, cur_len = 0;
                const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
                if (SUCCEEDED(buffer->Lock(&data, &max_len, &cur_len)) && data && cur_len >= expected) {
                    out.width = static_cast<int32_t>(width);
                    out.height = static_cast<int32_t>(height);
                    out.rgba.resize(expected);
                    for (size_t i = 0; i < expected; i += 4) {
                        out.rgba[i + 0] = data[i + 2];
                        out.rgba[i + 1] = data[i + 1];
                        out.rgba[i + 2] = data[i + 0];
                        out.rgba[i + 3] = 255u;
                    }
                    buffer->Unlock();
                }
                buffer->Release();
            }
            sample->Release();
        }
        return out;
    };

    RgbaImage img = readFrameAt(seek_100ns);
    if (!img.valid() && seek_100ns > 0) {
        PROPVARIANT zero_var;
        PropVariantInit(&zero_var);
        zero_var.vt = VT_I8;
        zero_var.hVal.QuadPart = 0;
        reader->SetCurrentPosition(GUID_NULL, zero_var);
        PropVariantClear(&zero_var);
        img = readFrameAt(0);
    }
    reader->Release();
    return img.valid() ? img.scaledToFit(max_w, max_h) : RgbaImage{};
}

} // namespace

bool platformVideoAvailable() noexcept {
    return true;
}

ThumbnailDecodeResult platformThumbnailForFile(std::string_view path_utf8,
                                               int32_t max_w, int32_t max_h) {
    ThumbnailDecodeResult res{};
    const std::wstring wpath = utf8ToWideNative(path_utf8);
    if (wpath.empty()) return res;

    if (isVideoExtension(path_utf8)) {
        if (auto sh = shellThumbnailOnly(wpath, max_w, max_h); sh.valid()) {
            res.image = std::move(sh);
            res.source = ThumbnailSource::PlatformCache;
            return res;
        }
        if (auto vf = wmfVideoThumbnail(wpath, max_w, max_h); vf.valid()) {
            res.image = std::move(vf);
            res.source = ThumbnailSource::Decoded;
            return res;
        }
        return res;
    }

    // Photos / RAW / HEIC: prefer fast WIC downsampling, then Windows Shell thumbnail cache.
    if (auto wic = wicDecodeThumbnail(wpath, path_utf8, max_w, max_h); wic.valid()) {
        res.image = std::move(wic);
        res.source = ThumbnailSource::Decoded;
        return res;
    }
    if (auto sh = shellThumbnailOnly(wpath, max_w, max_h); sh.valid()) {
        res.image = std::move(sh);
        res.source = ThumbnailSource::PlatformCache;
        return res;
    }
    return res;
}

} // namespace gauderio::ui::thumb_detail

#endif // _WIN32
