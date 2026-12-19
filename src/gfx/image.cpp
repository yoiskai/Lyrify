#include "gfx/image.h"

#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

#include "core/paths.h"

namespace ly::gfx {

static Image::Ptr from_source(IWICBitmapSource* src, int max_side) {
    if (!src) return nullptr;
    ComPtr<IWICBitmapSource> s = src;
    UINT w = 0, h = 0;
    s->GetSize(&w, &h);
    if (!w || !h) return nullptr;
    if (max_side > 0 && (static_cast<int>(w) > max_side || static_cast<int>(h) > max_side)) {
        double k = static_cast<double>(max_side) / std::max(w, h);
        UINT nw = std::max<UINT>(1, static_cast<UINT>(std::lround(w * k)));
        UINT nh = std::max<UINT>(1, static_cast<UINT>(std::lround(h * k)));
        ComPtr<IWICBitmapScaler> sc;
        if (SUCCEEDED(wic()->CreateBitmapScaler(&sc)) &&
            SUCCEEDED(sc->Initialize(s.Get(), nw, nh, WICBitmapInterpolationModeFant))) {
            s = sc;
            w = nw;
            h = nh;
        }
    }
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic()->CreateFormatConverter(&conv))) return nullptr;
    if (FAILED(conv->Initialize(s.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom)))
        return nullptr;
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data()))))
        return nullptr;
    return Image::from_pixels(static_cast<int>(w), static_cast<int>(h), std::move(px));
}

static Image::Ptr decode_stream(IStream* stream, int max_side, int want_size) {
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic()->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &dec))) return nullptr;
    UINT frames = 0;
    dec->GetFrameCount(&frames);
    UINT best = 0;
    if (frames > 1) {
        UINT best_w = 0;
        for (UINT i = 0; i < frames; ++i) {
            ComPtr<IWICBitmapFrameDecode> f;
            if (FAILED(dec->GetFrame(i, &f))) continue;
            UINT fw = 0, fh = 0;
            f->GetSize(&fw, &fh);
            bool better = best_w == 0 || (want_size > 0 ? ((fw >= static_cast<UINT>(want_size) && (best_w < static_cast<UINT>(want_size) || fw < best_w)) ||
                                                           (best_w < static_cast<UINT>(want_size) && fw > best_w))
                                                        : fw > best_w);
            if (better) {
                best = i;
                best_w = fw;
            }
        }
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(best, &frame))) return nullptr;
    return from_source(frame.Get(), max_side);
}

Image::Ptr Image::decode(std::string_view bytes, int max_side) {
    if (bytes.empty() || !wic()) return nullptr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())));
    if (!stream) return nullptr;
    return decode_stream(stream.Get(), max_side, 0);
}

Image::Ptr Image::load_file(const std::wstring& path) {
    std::string data;
    if (!read_file(path, data)) return nullptr;
    return decode(data);
}

Image::Ptr Image::from_resource(const wchar_t* name, int size) {
    HRSRC r = FindResourceW(nullptr, name, RT_RCDATA);
    if (!r) return nullptr;
    HGLOBAL g = LoadResource(nullptr, r);
    DWORD n = SizeofResource(nullptr, r);
    const void* p = g ? LockResource(g) : nullptr;
    if (!p || !n) return nullptr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(static_cast<const BYTE*>(p), n));
    if (!stream) return nullptr;
    Ptr img = decode_stream(stream.Get(), 0, size);
    if (img && size > 0 && (img->w() != size || img->h() != size)) img = img->resized(size, size);
    return img;
}

Image::Ptr Image::from_pixels(int w, int h, std::vector<uint32_t> pbgra) {
    auto img = std::make_shared<Image>();
    img->w_ = w;
    img->h_ = h;
    img->px_ = std::move(pbgra);
    return img;
}

static ComPtr<IWICBitmap> to_wic(const Image& im) {
    ComPtr<IWICBitmap> b;
    wic()->CreateBitmapFromMemory(static_cast<UINT>(im.w()), static_cast<UINT>(im.h()), GUID_WICPixelFormat32bppPBGRA,
                                  static_cast<UINT>(im.w() * 4), static_cast<UINT>(im.pixels().size() * 4),
                                  reinterpret_cast<BYTE*>(const_cast<uint32_t*>(im.pixels().data())), &b);
    return b;
}

Image::Ptr Image::resized(int w, int h) const {
    w = std::max(1, w);
    h = std::max(1, h);
    if (w == w_ && h == h_) return from_pixels(w_, h_, px_);
    auto src = to_wic(*this);
    if (!src) return nullptr;
    ComPtr<IWICBitmapScaler> sc;
    if (FAILED(wic()->CreateBitmapScaler(&sc))) return nullptr;
    auto mode = (w < w_ || h < h_) ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeHighQualityCubic;
    if (FAILED(sc->Initialize(src.Get(), static_cast<UINT>(w), static_cast<UINT>(h), mode))) return nullptr;
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    if (FAILED(sc->CopyPixels(nullptr, static_cast<UINT>(w * 4), static_cast<UINT>(px.size() * 4),
                              reinterpret_cast<BYTE*>(px.data()))))
        return nullptr;
    return from_pixels(w, h, std::move(px));
}

Image::Ptr Image::square() const {
    int side = std::min(w_, h_);
    int ox = (w_ - side) / 2, oy = (h_ - side) / 2;
    std::vector<uint32_t> px(static_cast<size_t>(side) * side);
    for (int y = 0; y < side; ++y)
        std::copy_n(px_.begin() + static_cast<ptrdiff_t>((y + oy) * w_ + ox), side, px.begin() + static_cast<ptrdiff_t>(y * side));
    return from_pixels(side, side, std::move(px));
}

Image::Ptr Image::inverted_rgb() const {
    std::vector<uint32_t> out(px_.size());
    for (size_t i = 0; i < px_.size(); ++i) {
        uint32_t p = px_[i];
        uint32_t a = p >> 24;
        uint32_t b = a - std::min(a, p & 0xFF), g = a - std::min(a, (p >> 8) & 0xFF), r = a - std::min(a, (p >> 16) & 0xFF);
        out[i] = b | (g << 8) | (r << 16) | (a << 24);
    }
    return from_pixels(w_, h_, std::move(out));
}

std::optional<Color> Image::vibrant() const {
    Ptr small = resized(32, 32);
    if (!small) return std::nullopt;
    std::map<uint32_t, int> counts;
    for (uint32_t p : small->px_) {
        uint32_t a = p >> 24;
        int b = static_cast<int>(p & 0xFF), g = static_cast<int>((p >> 8) & 0xFF), r = static_cast<int>((p >> 16) & 0xFF);
        if (a && a < 255) {
            r = r * 255 / static_cast<int>(a);
            g = g * 255 / static_cast<int>(a);
            b = b * 255 / static_cast<int>(a);
        }
        uint32_t q = (static_cast<uint32_t>(r / 24 * 24) << 16) | (static_cast<uint32_t>(g / 24 * 24) << 8) |
                     static_cast<uint32_t>(b / 24 * 24);
        counts[q]++;
    }
    double score = 0;
    std::optional<uint32_t> best;
    for (auto& [q, n] : counts) {
        int r = static_cast<int>(q >> 16), g = static_cast<int>((q >> 8) & 0xFF), b = static_cast<int>(q & 0xFF);
        int mx = std::max({r, g, b}), mn = std::min({r, g, b});
        double sat = mx ? static_cast<double>(mx - mn) / mx : 0;
        double sc = n * sat * sat * (0.35 + mx / 255.0);
        if (mx > 60 && sc > score) {
            best = q;
            score = sc;
        }
    }
    if (!best) return std::nullopt;
    int r = static_cast<int>(*best >> 16), g = static_cast<int>((*best >> 8) & 0xFF), b = static_cast<int>(*best & 0xFF);
    int mx = std::max({r, g, b});
    double k = mx < 220 ? 220.0 / mx : 1.0;
    auto lift = [&](int v) { return std::min(255, static_cast<int>(v * k)); };
    return Color::rgb(lift(r), lift(g), lift(b));
}

std::string Image::png() const {
    auto src = to_wic(*this);
    if (!src) return {};
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(nullptr, 0));
    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(wic()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) return {};
    enc->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    enc->CreateNewFrame(&frame, &props);
    frame->Initialize(props.Get());
    frame->SetSize(static_cast<UINT>(w_), static_cast<UINT>(h_));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    ComPtr<IWICFormatConverter> conv;
    wic()->CreateFormatConverter(&conv);
    conv->Initialize(src.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                     WICBitmapPaletteTypeCustom);
    frame->WriteSource(conv.Get(), nullptr);
    frame->Commit();
    enc->Commit();
    STATSTG st{};
    stream->Stat(&st, STATFLAG_NONAME);
    std::string out(static_cast<size_t>(st.cbSize.QuadPart), '\0');
    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    ULONG got = 0;
    stream->Read(out.data(), static_cast<ULONG>(out.size()), &got);
    out.resize(got);
    return out;
}

bool Image::save_png(const std::wstring& path) const {
    std::string data = png();
    return !data.empty() && write_file(path, data);
}

ID2D1Bitmap* Image::device_bitmap(ID2D1RenderTarget* rt, int gen) const {
    for (int i = 0; i < 2; ++i)
        if (dev_gen_[i] == gen && dev_[i]) return dev_[i].Get();
    if (w_ <= 0 || h_ <= 0) return nullptr;
    int slot = dev_next_;
    dev_next_ = (dev_next_ + 1) % 2;
    dev_[slot].Reset();
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(static_cast<UINT>(w_), static_cast<UINT>(h_)), px_.data(),
                                static_cast<UINT>(w_ * 4), bp, &dev_[slot])))
        return nullptr;
    dev_gen_[slot] = gen;
    return dev_[slot].Get();
}

Image::Ptr render_offscreen(int w, int h, float dpi_scale, const std::function<void(Canvas&)>& paint) {
    ComPtr<IWICBitmap> bmp;
    if (FAILED(wic()->CreateBitmap(static_cast<UINT>(w), static_cast<UINT>(h), GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapCacheOnDemand, &bmp)))
        return nullptr;
    ComPtr<ID2D1RenderTarget> rt;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                              96.0f * dpi_scale, 96.0f * dpi_scale);
    if (FAILED(d2d()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt))) return nullptr;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->BeginDraw();
    {
        Canvas c(rt.Get(), new_target_gen());
        paint(c);
    }
    rt->EndDraw();
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    bmp->CopyPixels(nullptr, static_cast<UINT>(w * 4), static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data()));
    return Image::from_pixels(w, h, std::move(px));
}

}
