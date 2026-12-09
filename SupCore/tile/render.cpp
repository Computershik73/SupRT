#include "tile/render.h"

#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace sup::tile {

namespace {

// The small bubble with its `s` (tools/make-icons.py).
struct Cmd {
    char op;
    float x1, y1, x2, y2;
};
const Cmd kBubbleS[] = {
#include "tile/glyphs.inc"
};

// WhatsApp's chat-list icons and default pictures (Sup/Assets/Wa), compiled
// in: supd runs outside the app's package and cannot reach its files.
const unsigned char kPhoto[] = {
#embed "inline-photo.png"
};
const unsigned char kVideo[] = {
#embed "inline-video.png"
};
const unsigned char kGif[] = {
#embed "inline-gif.png"
};
const unsigned char kMic[] = {
#embed "inline-mic.scale-240.png"
};
const unsigned char kAudio[] = {
#embed "inline-audio.png"
};
const unsigned char kSticker[] = {
#embed "inline-sticker.png"
};
const unsigned char kDoc[] = {
#embed "inline-doc.scale-240.png"
};
const unsigned char kLocation[] = {
#embed "inline-location.png"
};
const unsigned char kContact[] = {
#embed "inline-contact.png"
};
const unsigned char kPerson[] = {
#embed "default-contact-icon.scale-240.png"
};
const unsigned char kGroup[] = {
#embed "default-group-icon.scale-240.png"
};

struct Blob {
    const unsigned char *data;
    size_t size;
};
template <size_t N> Blob blob(const unsigned char (&a)[N]) { return {a, N}; }

Blob iconOf(Media m)
{
    switch (m) {
    case Media::Photo: return blob(kPhoto);
    case Media::Video: return blob(kVideo);
    case Media::Gif: return blob(kGif);
    case Media::Voice: return blob(kMic);
    case Media::Audio: return blob(kAudio);
    case Media::Sticker: return blob(kSticker);
    case Media::Document: return blob(kDoc);
    case Media::Location: return blob(kLocation);
    default: return blob(kContact);
    }
}

// The mock-up's sizes x 3 (scale 240 pixels).
const float kPad = 24;          // the tile's sides
const float kAvatar = 156;
const float kBubbleX = 210;     // kPad + kAvatar + a gap of 30
const float kTailW = 24, kTailH = 42;
const float kInTop = 18, kInSide = 24, kInBottom = 21;
const float kNameSize = 36, kNameLine = 9, kRule = 3, kRowGap = 9;
const float kTextSize = 33, kTextLine = 43, kTextBaseline = 34;
const float kIcon = 36, kIconGap = 9, kGroupGap = 30, kCountSize = 33;
const wchar_t kFamily[] = L"Segoe WP";

std::wstring wide(const std::string &s)
{
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
    return w;
}

D2D1_RECT_F rect(float l, float t, float r, float b) { return D2D1_RECT_F{l, t, r, b}; }

std::string hr(const char *what, HRESULT h)
{
    char buf[16];
    snprintf(buf, sizeof buf, "0x%08lx", static_cast<unsigned long>(h));
    return std::string(what) + " " + buf;
}

} // namespace

struct Renderer::Impl {
    bool com = false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory1> d2d;
    ComPtr<ID2D1Device> device;
    ComPtr<IDWriteFactory> dw;

    // A picture being drawn: the white layer and the holes, each a device
    // context drawing into its own bitmap.
    struct Layer {
        UINT w = 0, h = 0;
        ComPtr<ID2D1DeviceContext> rt;
        ComPtr<ID2D1Bitmap1> target;
        ComPtr<ID2D1SolidColorBrush> white;
    };

    static D2D1_BITMAP_PROPERTIES1 props(D2D1_BITMAP_OPTIONS options)
    {
        D2D1_BITMAP_PROPERTIES1 p = {};
        p.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        p.dpiX = p.dpiY = 96;
        p.bitmapOptions = options;
        return p;
    }

    HRESULT layer(int w, int h, Layer &l)
    {
        l.w = UINT(w);
        l.h = UINT(h);
        HRESULT r = device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &l.rt);
        if (FAILED(r)) return r;
        const D2D1_BITMAP_PROPERTIES1 p = props(D2D1_BITMAP_OPTIONS_TARGET);
        if (FAILED(r = l.rt->CreateBitmap(D2D1_SIZE_U{l.w, l.h}, nullptr, 0, &p, &l.target))) return r;
        l.rt->SetTarget(l.target.Get());
        l.rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        return l.rt->CreateSolidColorBrush(D2D1_COLOR_F{1, 1, 1, 1}, &l.white);
    }

    // The layer's pixels back from the device, premultiplied BGRA rows.
    HRESULT pixels(Layer &l, std::vector<BYTE> &out)
    {
        const D2D1_BITMAP_PROPERTIES1 p = props(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
        ComPtr<ID2D1Bitmap1> cpu;
        HRESULT r = l.rt->CreateBitmap(D2D1_SIZE_U{l.w, l.h}, nullptr, 0, &p, &cpu);
        if (FAILED(r)) return r;
        if (FAILED(r = cpu->CopyFromBitmap(nullptr, l.target.Get(), nullptr))) return r;
        D2D1_MAPPED_RECT m = {};
        if (FAILED(r = cpu->Map(D2D1_MAP_OPTIONS_READ, &m))) return r;
        out.resize(size_t(l.w) * l.h * 4);
        for (UINT y = 0; y < l.h; ++y)
            std::copy(m.bits + size_t(y) * m.pitch, m.bits + size_t(y) * m.pitch + l.w * 4, &out[size_t(y) * l.w * 4]);
        return cpu->Unmap();
    }

    HRESULT format(float size, DWRITE_FONT_WEIGHT weight, IDWriteTextFormat **out)
    {
        return dw->CreateTextFormat(kFamily, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                    L"", out);
    }

    // One line, cut with "…" at maxWidth.
    HRESULT line(const std::wstring &text, float size, DWRITE_FONT_WEIGHT weight, float maxWidth,
                 IDWriteTextLayout **out)
    {
        ComPtr<IDWriteTextFormat> f;
        HRESULT r = format(size, weight, &f);
        if (FAILED(r)) return r;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> dots;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(f.Get(), &dots))) {
            DWRITE_TRIMMING t = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&t, dots.Get());
        }
        return dw->CreateTextLayout(text.c_str(), UINT32(text.size()), f.Get(), maxWidth, 10000, out);
    }

    // A picture from bytes or a file, as a bitmap of `rt`, `w` x `h`.
    HRESULT bitmap(const Blob *bytes, const std::wstring &file, UINT w, UINT h, ID2D1RenderTarget *rt,
                   ID2D1Bitmap **out)
    {
        ComPtr<IWICBitmapDecoder> dec;
        HRESULT r;
        if (bytes) {
            ComPtr<IWICStream> s;
            r = wic->CreateStream(&s);
            if (SUCCEEDED(r)) r = s->InitializeFromMemory(const_cast<BYTE *>(bytes->data), DWORD(bytes->size));
            if (SUCCEEDED(r)) r = wic->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec);
        } else {
            r = wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
        }
        if (FAILED(r)) return r;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(r = dec->GetFrame(0, &frame))) return r;
        ComPtr<IWICBitmapScaler> sc;
        if (FAILED(r = wic->CreateBitmapScaler(&sc))) return r;
        if (FAILED(r = sc->Initialize(frame.Get(), w, h, WICBitmapInterpolationModeFant))) return r;
        ComPtr<IWICFormatConverter> cv;
        if (FAILED(r = wic->CreateFormatConverter(&cv))) return r;
        r = cv->Initialize(sc.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                           WICBitmapPaletteTypeCustom);
        if (FAILED(r)) return r;
        return rt->CreateBitmapFromWicBitmap(cv.Get(), nullptr, out);
    }

    // white x (1 - hole), into the white layer, then the PNG.
    HRESULT finish(Layer &white, Layer *holes, const std::string &out)
    {
        HRESULT r = white.rt->EndDraw();
        if (FAILED(r)) return r;
        std::vector<BYTE> pw, ph;
        if (FAILED(r = pixels(white, pw))) return r;
        if (holes) {
            if (FAILED(r = holes->rt->EndDraw())) return r;
            if (FAILED(r = pixels(*holes, ph))) return r;
            for (size_t i = 0; i < pw.size(); i += 4) {
                const unsigned keep = 255 - ph[i + 3];
                for (int c = 0; c < 4; ++c) pw[i + c] = BYTE((pw[i + c] * keep + 127) / 255);
            }
        }
        ComPtr<IWICBitmap> bmp;
        r = wic->CreateBitmapFromMemory(white.w, white.h, GUID_WICPixelFormat32bppPBGRA, white.w * 4, UINT(pw.size()),
                                        pw.data(), &bmp);
        if (FAILED(r)) return r;
        ComPtr<IWICStream> s;
        if (FAILED(r = wic->CreateStream(&s))) return r;
        if (FAILED(r = s->InitializeFromFilename(wide(out).c_str(), GENERIC_WRITE))) return r;
        ComPtr<IWICBitmapEncoder> enc;
        if (FAILED(r = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) return r;
        if (FAILED(r = enc->Initialize(s.Get(), WICBitmapEncoderNoCache))) return r;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(r = enc->CreateNewFrame(&frame, nullptr))) return r;
        if (FAILED(r = frame->Initialize(nullptr))) return r;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;  // PNG keeps straight alpha
        if (FAILED(r = frame->SetPixelFormat(&fmt))) return r;
        if (FAILED(r = frame->WriteSource(bmp.Get(), nullptr))) return r;
        if (FAILED(r = frame->Commit())) return r;
        return enc->Commit();
    }
};

Renderer::Renderer() : d_(new Impl)
{
    const HRESULT c = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    d_->com = SUCCEEDED(c);
    HRESULT r = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d_->wic));
    if (FAILED(r)) {
        error_ = hr("WIC", r);
        return;
    }
    if (FAILED(r = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr,
                                     reinterpret_cast<void **>(d_->d2d.GetAddressOf())))) {
        error_ = hr("Direct2D", r);
        return;
    }
    // A hardware device (WARP where there is none: a host without a GPU). The
    // phone's Direct2D has no software target: a WIC render target failed
    // there with D2DERR_DISPLAY_FORMAT_NOT_SUPPORTED (0x8899000B).
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3,  D3D_FEATURE_LEVEL_9_2,
                                        D3D_FEATURE_LEVEL_9_1};
    ComPtr<ID3D11Device> d3d;
    r = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                          UINT(std::size(levels)), D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(r))
        r = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                              UINT(std::size(levels)), D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(r)) {
        error_ = hr("Direct3D", r);
        return;
    }
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(r = d3d.As(&dxgi)) || FAILED(r = d_->d2d->CreateDevice(dxgi.Get(), &d_->device))) {
        error_ = hr("Direct2D device", r);
        return;
    }
    if (FAILED(r = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown **>(d_->dw.GetAddressOf())))) {
        error_ = hr("DirectWrite", r);
        return;
    }
    ok_ = true;
}

Renderer::~Renderer()
{
    const bool com = d_->com;
    delete d_;  // the factories go before COM does
    if (com) CoUninitialize();
}

bool Renderer::drawCard(const Card &card, const std::string &avatar, const std::string &out)
{
    if (!ok_) return false;
    Impl &d = *d_;
    Impl::Layer white, holes;
    HRESULT r = d.layer(kWide, kTall, white);
    if (SUCCEEDED(r)) r = d.layer(kWide, kTall, holes);
    if (FAILED(r)) {
        error_ = hr("layers", r);
        return false;
    }
    const float inLeft = kBubbleX + kInSide, inWidth = kWide - kPad - kInSide - inLeft;

    // The rows: the name, its rule, the text (up to two lines), the media.
    ComPtr<IDWriteTextLayout> name, text;
    if (FAILED(r = d.line(wide(card.title), kNameSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, inWidth, &name))) {
        error_ = hr("name", r);
        return false;
    }
    DWRITE_TEXT_METRICS nm = {};
    name->GetMetrics(&nm);
    float textH = 0;
    if (!card.text.empty()) {
        ComPtr<IDWriteTextFormat> f;
        if (FAILED(r = d.format(kTextSize, DWRITE_FONT_WEIGHT_NORMAL, &f))) {
            error_ = hr("text", r);
            return false;
        }
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        f->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, kTextLine, kTextBaseline);
        ComPtr<IDWriteInlineObject> dots;
        if (SUCCEEDED(d.dw->CreateEllipsisTrimmingSign(f.Get(), &dots))) {
            DWRITE_TRIMMING t = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&t, dots.Get());  // the lines past the box go, "…" ends the last one
        }
        const std::wstring w = wide(card.text);
        if (FAILED(r = d.dw->CreateTextLayout(w.c_str(), UINT32(w.size()), f.Get(), inWidth, 2 * kTextLine, &text))) {
            error_ = hr("text", r);
            return false;
        }
        DWRITE_TEXT_METRICS tm = {};
        text->GetMetrics(&tm);
        textH = std::min<UINT32>(tm.lineCount, 2) * kTextLine;
    }
    bool media = false;
    for (int n : card.media) media = media || n > 0;

    float h = kInTop + nm.height + kNameLine + kRule + kInBottom;
    if (text) h += kRowGap + textH;
    if (media) h += kRowGap + kIcon;
    const float top = std::floor((kTall - h) / 2), mid = top + h / 2;

    // The white: the bubble with its tail towards the picture, and the picture.
    ID2D1RenderTarget *w = white.rt.Get();
    w->BeginDraw();
    w->Clear(D2D1_COLOR_F{0, 0, 0, 0});
    w->FillRectangle(rect(kBubbleX, top, kWide - kPad, top + h), white.white.Get());
    ComPtr<ID2D1PathGeometry> tail;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(d.d2d->CreatePathGeometry(&tail)) && SUCCEEDED(tail->Open(&sink))) {
        sink->BeginFigure(D2D1_POINT_2F{kBubbleX + 1, mid - kTailH / 2}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1_POINT_2F{kBubbleX - kTailW, mid});
        sink->AddLine(D2D1_POINT_2F{kBubbleX + 1, mid + kTailH / 2});
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        w->FillGeometry(tail.Get(), white.white.Get());
    }
    ComPtr<ID2D1Bitmap> pic;
    const std::wstring file = wide(avatar);
    if (avatar.empty() || FAILED(d.bitmap(nullptr, file, UINT(kAvatar), UINT(kAvatar), w, &pic))) {
        const Blob none = card.group ? blob(kGroup) : blob(kPerson);
        d.bitmap(&none, std::wstring(), UINT(kAvatar), UINT(kAvatar), w, &pic);
    }
    if (pic) {
        const float y = std::floor((kTall - kAvatar) / 2);
        w->DrawBitmap(pic.Get(), rect(kPad, y, kPad + kAvatar, y + kAvatar));
    }

    // The holes: the name, its rule at half, the text, the media and their counts.
    ID2D1RenderTarget *o = holes.rt.Get();
    o->BeginDraw();
    o->Clear(D2D1_COLOR_F{0, 0, 0, 0});
    float y = top + kInTop;
    o->DrawTextLayout(D2D1_POINT_2F{inLeft, y}, name.Get(), holes.white.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    y += nm.height + kNameLine;
    holes.white->SetOpacity(0.5f);
    o->FillRectangle(rect(inLeft, y, inLeft + inWidth, y + kRule), holes.white.Get());
    holes.white->SetOpacity(1);
    y += kRule;
    if (text) {
        y += kRowGap;
        o->PushAxisAlignedClip(rect(inLeft, y, inLeft + inWidth, y + textH), D2D1_ANTIALIAS_MODE_ALIASED);
        o->DrawTextLayout(D2D1_POINT_2F{inLeft, y}, text.Get(), holes.white.Get());
        o->PopAxisAlignedClip();
        y += textH;
    }
    if (media) {
        y += kRowGap;
        float x = inLeft;
        for (size_t k = 0; k < card.media.size() && x < inLeft + inWidth; ++k) {
            if (card.media[k] == 0) continue;
            const Blob b = iconOf(Media(k));
            ComPtr<ID2D1Bitmap> icon;
            float iw = kIcon;
            // The icons are not square (the mic is tall): kIcon high, their own width.
            {
                ComPtr<IWICStream> s;
                ComPtr<IWICBitmapDecoder> dec;
                ComPtr<IWICBitmapFrameDecode> f;
                UINT pw = 0, ph = 0;
                if (SUCCEEDED(d.wic->CreateStream(&s)) &&
                    SUCCEEDED(s->InitializeFromMemory(const_cast<BYTE *>(b.data), DWORD(b.size))) &&
                    SUCCEEDED(d.wic->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) &&
                    SUCCEEDED(dec->GetFrame(0, &f)) && SUCCEEDED(f->GetSize(&pw, &ph)) && ph > 0)
                    iw = std::round(kIcon * pw / ph);
            }
            if (SUCCEEDED(d.bitmap(&b, std::wstring(), UINT(iw), UINT(kIcon), o, &icon)))
                o->DrawBitmap(icon.Get(), rect(x, y, x + iw, y + kIcon));
            x += iw + kIconGap;
            ComPtr<IDWriteTextLayout> count;
            if (SUCCEEDED(d.line(std::to_wstring(card.media[k]), kCountSize, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                 inLeft + inWidth - x, &count))) {
                DWRITE_TEXT_METRICS cm = {};
                count->GetMetrics(&cm);
                o->DrawTextLayout(D2D1_POINT_2F{x, y + (kIcon - cm.height) / 2}, count.Get(), holes.white.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                x += cm.widthIncludingTrailingWhitespace + kGroupGap;
            }
        }
    }
    if (FAILED(r = d.finish(white, &holes, out))) {
        error_ = hr("card", r);
        return false;
    }
    return true;
}

bool Renderer::drawCount(int64_t unread, int size, const std::string &out)
{
    if (!ok_) return false;
    Impl &d = *d_;
    Impl::Layer l;
    HRESULT r = d.layer(size, size, l);
    if (FAILED(r)) {
        error_ = hr("layer", r);
        return false;
    }
    const std::wstring n = unread > 99 ? std::wstring(L"99+") : std::to_wstring(unread);
    const bool medium = size == kMedium;
    // The mark's 100x100 box: 56 (of the medium tile's 120) and 38 (of the small one's 56) on the mock-up.
    const float k = medium ? 1.68f : 1.14f;

    // Medium: the count right of the bubble, its digits exactly the rectangle's
    // height (Segoe WP Light's digits are 0.712 em) on its bottom edge, 17 units
    // apart; the two centred together. Small: the count at the corner.
    ComPtr<IDWriteTextLayout> digits;
    if (medium) r = d.line(n, 78.7f * k, DWRITE_FONT_WEIGHT_LIGHT, 1000, &digits);
    else r = d.line(n, kCountSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, 1000, &digits);
    if (FAILED(r)) {
        error_ = hr("count", r);
        return false;
    }
    DWRITE_TEXT_METRICS m = {};
    digits->GetMetrics(&m);
    DWRITE_LINE_METRICS lm = {};
    UINT32 lines = 0;
    digits->GetLineMetrics(&lm, 1, &lines);
    float ox, oy = std::floor(size / 2.0f - 50 * k);
    if (medium) ox = std::floor(size / 2.0f - (12 * k + 105 * k + m.widthIncludingTrailingWhitespace) / 2);
    else ox = std::floor(size / 2.0f - 50 * k);

    ID2D1RenderTarget *rt = l.rt.Get();
    rt->BeginDraw();
    rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});
    ComPtr<ID2D1PathGeometry> g;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(d.d2d->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&sink))) {
        sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);  // the letter's contours cut the bubble
        bool open = false;
        for (const Cmd &c : kBubbleS) {
            const D2D1_POINT_2F p1{ox + c.x1 * k, oy + c.y1 * k}, p2{ox + c.x2 * k, oy + c.y2 * k};
            switch (c.op) {
            case 'M':
                if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->BeginFigure(p1, D2D1_FIGURE_BEGIN_FILLED);
                open = true;
                break;
            case 'L': sink->AddLine(p1); break;
            case 'Q': sink->AddQuadraticBezier(D2D1_QUADRATIC_BEZIER_SEGMENT{p1, p2}); break;
            default:
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                open = false;
            }
        }
        if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        rt->FillGeometry(g.Get(), l.white.Get());
    }
    if (medium)
        rt->DrawTextLayout(D2D1_POINT_2F{ox + 105 * k, oy + 72 * k - lm.baseline}, digits.Get(), l.white.Get());
    else  // the mock-up's corner: 4 and 2 from the edges
        rt->DrawTextLayout(D2D1_POINT_2F{size - 12 - m.widthIncludingTrailingWhitespace, size - 6 - m.height},
                           digits.Get(), l.white.Get());
    if (FAILED(r = d.finish(l, nullptr, out))) {
        error_ = hr("count", r);
        return false;
    }
    return true;
}

Pixels readPng(const std::string &path)
{
    Pixels p;
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return p;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> f;
    ComPtr<IWICFormatConverter> cv;
    UINT w = 0, h = 0;
    if (FAILED(wic->CreateDecoderFromFilename(wide(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &dec)) ||
        FAILED(dec->GetFrame(0, &f)) || FAILED(f->GetSize(&w, &h)) || FAILED(wic->CreateFormatConverter(&cv)) ||
        FAILED(cv->Initialize(f.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                              WICBitmapPaletteTypeCustom)))
        return p;
    p.bgra.resize(size_t(w) * h * 4);
    if (FAILED(cv->CopyPixels(nullptr, w * 4, UINT(p.bgra.size()), p.bgra.data()))) {
        p.bgra.clear();
        return p;
    }
    p.width = int(w);
    p.height = int(h);
    return p;
}

} // namespace sup::tile
