#include "ui/canvas.h"
#include "core/format.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>
#include <d2d1.h>
#include <dwrite_3.h>
#include "ui/resource.h"

namespace showme {

namespace {

D2D1_COLOR_F toFloat(Color c, float alpha = 1) {
    return {static_cast<float>(c >> 16 & 255) / 255.f, static_cast<float>(c >> 8 & 255) / 255.f, static_cast<float>(c & 255) / 255.f, alpha};
}

struct StyleDef { float size, weight, width; };
constexpr StyleDef kStyle[] = {
    {14, 600, 100}, {28, 500, 88}, {28, 600, 88}, {15, 500, 88}, {15, 600, 88}, {12, 400, 100},
    {16, 600, 100}, {13, 400, 100}, {13, 600, 100}, {18, 600, 100}, {18, 500, 88}, {18, 600, 88}};
static_assert(std::size(kStyle) == static_cast<size_t>(Style::Count));

// Liest den Teil der SVG-Pfadsprache, den die Icons verwenden: M L H V C S A Z, absolut und relativ.
class PathReader {
public:
    PathReader(const wchar_t* text, ID2D1GeometrySink* sink) : p_(text), sink_(sink) {}

    void run() {
        wchar_t cmd = 0;
        while (skip(), *p_) {
            if (isalpha(*p_)) cmd = *p_++;
            step(cmd);
            if (cmd == L'M') cmd = L'L'; else if (cmd == L'm') cmd = L'l';
        }
        end(false);
    }

private:
    static bool isalpha(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'); }
    void skip() { while (*p_ == L' ' || *p_ == L',') ++p_; }
    float number() {
        skip();
        const bool minus = *p_ == L'-';
        if (minus) ++p_;
        float v = 0, place = 1;
        while (*p_ >= L'0' && *p_ <= L'9') v = v * 10 + static_cast<float>(*p_++ - L'0');
        if (*p_ == L'.') for (++p_; *p_ >= L'0' && *p_ <= L'9'; ++p_) v += static_cast<float>(*p_ - L'0') * (place *= 0.1f);
        return minus ? -v : v;
    }
    D2D1_POINT_2F point(bool rel) { const float x = number(), y = number(); return rel ? D2D1_POINT_2F{at_.x + x, at_.y + y} : D2D1_POINT_2F{x, y}; }
    void begin() { if (!open_) { sink_->BeginFigure(at_, D2D1_FIGURE_BEGIN_HOLLOW); start_ = at_; open_ = true; } }
    void end(bool closed) { if (open_) sink_->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN); open_ = false; }
    void lineTo(D2D1_POINT_2F q) { begin(); sink_->AddLine(q); at_ = control_ = q; }

    void step(wchar_t cmd) {
        const bool rel = cmd >= L'a';
        switch (rel ? cmd - 32 : cmd) {
            case L'M': end(false); at_ = control_ = point(rel); break;
            case L'L': lineTo(point(rel)); break;
            case L'H': { const float x = number(); lineTo({rel ? at_.x + x : x, at_.y}); break; }
            case L'V': { const float y = number(); lineTo({at_.x, rel ? at_.y + y : y}); break; }
            case L'C': case L'S': {
                begin();
                const D2D1_POINT_2F a = (cmd | 32) == L'c' ? point(rel) : D2D1_POINT_2F{2 * at_.x - control_.x, 2 * at_.y - control_.y};
                const D2D1_POINT_2F b = point(rel), q = point(rel);
                sink_->AddBezier({a, b, q});
                control_ = b; at_ = q;
                break;
            }
            case L'A': {
                begin();
                const float rx = number(), ry = number(), turn = number();
                const bool large = number() != 0, sweep = number() != 0;
                const D2D1_POINT_2F q = point(rel);
                sink_->AddArc({q, {rx, ry}, turn, sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                               large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
                at_ = control_ = q;
                break;
            }
            case L'Z': end(true); at_ = control_ = start_; break;
            default: while (*p_) ++p_; break;
        }
    }

    const wchar_t* p_;
    ID2D1GeometrySink* sink_;
    D2D1_POINT_2F at_{}, control_{}, start_{};
    bool open_ = false;
};

} // namespace

FontData embeddedFont() {
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(IDR_FONT), RT_RCDATA);
    if (!found) return {};
    return {LockResource(LoadResource(module, found)), SizeofResource(module, found)};
}

// ---- Aufbau und Abbau ------------------------------------------------------------------------

Canvas::Canvas() = default;
Canvas::~Canvas() { close(); }

bool Canvas::open(int width, int height, float dpi) {
    if (isOpen() && width == width_ && height == height_ && dpi / 96 == scale_) return true;
    if (!dc_) dc_ = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const HBITMAP fresh = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dc_ || !fresh) { close(); return false; }
    const HGDIOBJ old = SelectObject(dc_, fresh);
    if (bitmap_) DeleteObject(bitmap_); else before_ = old;
    bitmap_ = fresh;
    pixels_ = static_cast<uint32_t*>(bits);
    width_ = width; height_ = height; scale_ = dpi / 96;

    if (!d2d_ && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void**>(d2d_.put())))) { close(); return false; }
    if (!target_) {
        const D2D1_RENDER_TARGET_PROPERTIES props{D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, dpi, dpi,
                                                  D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
        if (FAILED(d2d_->CreateDCRenderTarget(&props, target_.put())) || FAILED(target_->CreateSolidColorBrush(toFloat(0), brush_.put())) || !openText()) {
            close();
            return false;
        }
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    target_->SetDpi(dpi, dpi);
    return true;
}

bool Canvas::openText() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory6), reinterpret_cast<IUnknown**>(dwrite_.put())))) return false;
    const FontData font = embeddedFont();
    Com<IDWriteFontFile> file;
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet> set;
    // Der Besitzer-Zeiger sagt DirectWrite, dass die Ressource bestehen bleibt und nicht kopiert werden muss.
    bool own = font.data && SUCCEEDED(dwrite_->CreateInMemoryFontFileLoader(loader_.put())) &&
                     SUCCEEDED(dwrite_->RegisterFontFileLoader(loader_.get())) &&
                     SUCCEEDED(loader_->CreateInMemoryFontFileReference(dwrite_.get(), font.data, font.size, d2d_.get(), file.put())) &&
                     SUCCEEDED(dwrite_->CreateFontSetBuilder(builder.put())) && SUCCEEDED(builder->AddFontFile(file.get())) &&
                     SUCCEEDED(builder->CreateFontSet(set.put())) &&
                     SUCCEEDED(dwrite_->CreateFontCollectionFromFontSet(set.get(), DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, fonts_.put()));
    // Die Datei nennt ihre Familie nach dem Standardschnitt, deshalb gilt der Name aus der Sammlung.
    wchar_t family[64] = L"Segoe UI Variable";
    if (own) {
        Com<IDWriteFontFamily2> first;
        Com<IDWriteLocalizedStrings> names;
        own = fonts_->GetFontFamilyCount() && SUCCEEDED(fonts_->GetFontFamily(0, first.put())) && SUCCEEDED(first->GetFamilyNames(names.put())) &&
              SUCCEEDED(names->GetString(0, family, static_cast<UINT32>(std::size(family))));
    }
    for (int i = 0; i < kStyles; ++i) {
        const DWRITE_FONT_AXIS_VALUE axes[] = {{DWRITE_FONT_AXIS_TAG_WEIGHT, kStyle[i].weight}, {DWRITE_FONT_AXIS_TAG_WIDTH, kStyle[i].width}};
        Com<IDWriteTextFormat3> made;
        if (FAILED(dwrite_->CreateTextFormat(family, own ? fonts_.get() : nullptr, axes, 2, kStyle[i].size, tr(L"de-DE", L"en-US"), made.put())) ||
            FAILED(made->QueryInterface(format_[i].put()))) return false;
        format_[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (FAILED(dwrite_->CreateTypography(tabular_.put()))) return false;
    tabular_->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
    for (int i = 0; i < kStyles; ++i) {
        Com<IDWriteTextLayout> layout;
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        if (!makeLayout(L"0", static_cast<Style>(i), layout.put()) || FAILED(layout->GetLineMetrics(&line, 1, &lines))) return false;
        ascent_[i] = line.baseline;
    }
    return true;
}

void Canvas::close() {
    for (auto& p : path_) p.reset();
    for (auto& f : format_) f.reset();
    round_.reset();
    tabular_.reset();
    fonts_.reset();
    if (loader_ && dwrite_) dwrite_->UnregisterFontFileLoader(loader_.get());
    loader_.reset();
    dwrite_.reset();
    brush_.reset();
    target_.reset();
    d2d_.reset();
    if (dc_) {
        if (before_) SelectObject(dc_, before_);
        DeleteDC(dc_);
    }
    if (bitmap_) DeleteObject(bitmap_);
    dc_ = nullptr; bitmap_ = nullptr; before_ = nullptr; pixels_ = nullptr;
    width_ = height_ = 0;
}

// ---- Durchgänge ------------------------------------------------------------------------------

void Canvas::beginDots(Color background) {
    GdiFlush();
    dots_ = true;
    clipped_ = false;
    shift_ = 0;
    std::fill_n(pixels_, static_cast<size_t>(width_) * static_cast<size_t>(height_), background | 0xFF000000);
}

bool Canvas::beginInk() {
    dots_ = false;
    clipped_ = false;
    shift_ = 0;
    const RECT all{0, 0, width_, height_};
    if (FAILED(target_->BindDC(dc_, &all))) return false;
    target_->BeginDraw();
    resetTransform();
    return true;
}

bool Canvas::endInk() {
    const HRESULT hr = target_->EndDraw();
    GdiFlush();
    if (hr == D2DERR_RECREATE_TARGET) { close(); return false; }
    return SUCCEEDED(hr);
}

void Canvas::resetTransform() { target_->SetTransform(D2D1_MATRIX_3X2_F{1, 0, 0, 1, 0, shift_}); }

void Canvas::scrollBegin(float dy, float top, float bottom) {
    shift_ = std::round(dy * scale_) / scale_;
    clipTop_ = top; clipBottom_ = bottom;
    clipped_ = true;
    if (!dots_) {
        target_->SetTransform(D2D1_MATRIX_3X2_F{1, 0, 0, 1, 0, 0});
        target_->PushAxisAlignedClip({0, top, static_cast<float>(width_) / scale_, bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
        resetTransform();
    }
}

void Canvas::scrollEnd() {
    if (!clipped_) return;
    clipped_ = false;
    shift_ = 0;
    if (!dots_) { target_->PopAxisAlignedClip(); resetTransform(); }
}

// ---- Punkte und Flächen ----------------------------------------------------------------------

void Canvas::fill(float x, float y, float w, float h, Color c) {
    if (!dots_) return;
    y += shift_;
    auto px = [this](float v, int max) { return std::clamp(static_cast<int>(std::lround(v * scale_)), 0, max); };
    const int x0 = px(x, width_), x1 = px(x + w, width_);
    const int y0 = px(clipped_ ? std::max(y, clipTop_) : y, height_), y1 = px(clipped_ ? std::min(y + h, clipBottom_) : y + h, height_);
    for (int row = y0; row < y1; ++row) std::fill(pixels_ + row * width_ + x0, pixels_ + row * width_ + std::max(x0, x1), c | 0xFF000000);
}

void Canvas::dot(float x, float y, float r, Color c, float alpha) {
    if (!dots_) return;
    const float cx = x * scale_, cy = (y + shift_) * scale_, rr = r * scale_;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rr - 0.5f))), x1 = std::min(width_ - 1, static_cast<int>(std::ceil(cx + rr)));
    int y0 = std::max(0, static_cast<int>(std::floor(cy - rr - 0.5f))), y1 = std::min(height_ - 1, static_cast<int>(std::ceil(cy + rr)));
    if (clipped_) { y0 = std::max(y0, static_cast<int>(clipTop_ * scale_)); y1 = std::min(y1, static_cast<int>(clipBottom_ * scale_) - 1); }
    // Unter einem halben Pixel Radius trägt die Deckung die Größe, sonst verschwänden kleine Punkte.
    const float faint = rr < 0.5f ? rr * 2 : 1;
    for (int py = y0; py <= y1; ++py) {
        const float dy = static_cast<float>(py) + 0.5f - cy;
        uint32_t* row = pixels_ + static_cast<ptrdiff_t>(py) * width_;
        for (int pxl = x0; pxl <= x1; ++pxl) {
            const float dx = static_cast<float>(pxl) + 0.5f - cx;
            const float cover = std::clamp(std::max(rr, 0.5f) + 0.5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f) * alpha * faint;
            if (cover <= 0) continue;
            const uint32_t a = static_cast<uint32_t>(cover * 256 + 0.5f), b = 256 - a, d = row[pxl];
            row[pxl] = 0xFF000000 | (((c & 0xFF00FF) * a + (d & 0xFF00FF) * b) >> 8 & 0xFF00FF) | (((c & 0xFF00) * a + (d & 0xFF00) * b) >> 8 & 0xFF00);
        }
    }
}

// ---- Linien ----------------------------------------------------------------------------------

float Canvas::snap(float v) const { return std::round(v * scale_) / scale_; }

ID2D1SolidColorBrush* Canvas::brush(Color c, float alpha) {
    brush_->SetColor(toFloat(c, alpha));
    return brush_.get();
}

void Canvas::rect(float x, float y, float w, float h, Color c, float radius, float alpha) {
    if (dots_ || w <= 0 || h <= 0) return;
    if (onDrawn) onDrawn({x, y, w, h, nullptr, false});
    if (radius <= 0) {
        // Kanten auf Gerätepixel, mindestens ein Pixel breit
        const float x0 = snap(x), y0 = snap(y), one = 1 / scale_;
        target_->FillRectangle({x0, y0, std::max(x0 + one, snap(x + w)), std::max(y0 + one, snap(y + h))}, brush(c, alpha));
    } else {
        const float r = std::min({radius, w / 2, h / 2});
        target_->FillRoundedRectangle(D2D1_ROUNDED_RECT{{x, snap(y), x + w, snap(y + h)}, r, r}, brush(c, alpha));
    }
}

void Canvas::frameRect(float x, float y, float w, float h, float stroke, Color c, float radius) {
    if (dots_) return;
    const float s = std::max(1.f, std::round(stroke * scale_)) / scale_, i = s / 2;
    target_->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{snap(x) + i, snap(y) + i, snap(x + w) - i, snap(y + h) - i}, radius, radius}, brush(c), s);
}

void Canvas::line(float x1, float y1, float x2, float y2, float stroke, Color c, Dash dash) {
    const Point p[] = {{x1, y1}, {x2, y2}};
    polyline(p, 2, stroke, c, dash);
}

void Canvas::polyline(const Point* p, int n, float stroke, Color c, Dash dash) {
    if (dots_ || n < 2) return;
    ID2D1SolidColorBrush* const b = brush(c);
    if (n == 2 && (p[0].x == p[1].x || p[0].y == p[1].y)) {
        const float s = std::max(1.f, std::round(stroke * scale_)) / scale_;
        const bool vertical = p[0].x == p[1].x;
        const float from = vertical ? std::min(p[0].y, p[1].y) : std::min(p[0].x, p[1].x), to = vertical ? std::max(p[0].y, p[1].y) : std::max(p[0].x, p[1].x);
        const float across = snap((vertical ? p[0].x : p[0].y) - s / 2);
        const float on = dash.on > 0 ? dash.on : to - from, step = dash.on > 0 ? dash.on + dash.off : to - from + 1;
        for (float a = from; a < to; a += step) {
            const float e = std::min(a + on, to);
            target_->FillRectangle(vertical ? D2D1_RECT_F{across, a, across + s, e} : D2D1_RECT_F{a, across, e, across + s}, b);
        }
        return;
    }
    Com<ID2D1PathGeometry> geometry;
    Com<ID2D1GeometrySink> sink;
    Com<ID2D1StrokeStyle> style;
    if (FAILED(d2d_->CreatePathGeometry(geometry.put())) || FAILED(geometry->Open(sink.put()))) return;
    sink->BeginFigure({p[0].x, p[0].y}, D2D1_FIGURE_BEGIN_HOLLOW);
    for (int i = 1; i < n; ++i) sink->AddLine({p[i].x, p[i].y});
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    const float w = std::max(stroke, 0.75f / scale_), pattern[] = {dash.on / w, dash.off / w};
    const D2D1_STROKE_STYLE_PROPERTIES props{D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10,
                                             dash.on > 0 ? D2D1_DASH_STYLE_CUSTOM : D2D1_DASH_STYLE_SOLID, 0};
    d2d_->CreateStrokeStyle(props, dash.on > 0 ? pattern : nullptr, dash.on > 0 ? 2 : 0, style.put());
    target_->DrawGeometry(geometry.get(), b, w, style.get());
}

void Canvas::circle(float x, float y, float r, float stroke, Color c) {
    if (!dots_) target_->DrawEllipse({{x, y}, r, r}, brush(c), stroke);
}

void Canvas::disc(float x, float y, float r, Color c) {
    if (!dots_) target_->FillEllipse({{x, y}, r, r}, brush(c));
}

// ---- Icons -----------------------------------------------------------------------------------

ID2D1PathGeometry* Canvas::path(int slot, const wchar_t* data) {
    if (!path_[slot]) {
        Com<ID2D1GeometrySink> sink;
        if (FAILED(d2d_->CreatePathGeometry(path_[slot].put())) || FAILED(path_[slot]->Open(sink.put()))) return nullptr;
        PathReader(data, sink.get()).run();
        sink->Close();
    }
    return path_[slot].get();
}

void Canvas::strokePath(int slot, const wchar_t* data, float x, float y, float size, float stroke, Color c) {
    ID2D1PathGeometry* const g = path(slot, data);
    if (!g) return;
    if (!round_) {
        const D2D1_STROKE_STYLE_PROPERTIES props{D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_SOLID, 0};
        d2d_->CreateStrokeStyle(props, nullptr, 0, round_.put());
    }
    const float k = size / 24;
    target_->SetTransform(D2D1_MATRIX_3X2_F{k, 0, 0, k, x, y + shift_});
    target_->DrawGeometry(g, brush(c), stroke / k, round_.get());
    resetTransform();
}

void Canvas::resourceIcon(Resource r, float x, float y, float size, Color accent, bool known, const Theme& t) {
    if (dots_) return;
    const int i = static_cast<int>(r);
    const ResourceIcon& icon = kResourceIcon[i];
    const float outline = size >= 56 ? 1.35f : size >= 44 ? 1.25f : 1.1f, detail = size >= 56 ? 1.f : size >= 44 ? 0.9f : 0.75f;
    strokePath(i * 3, icon.detail, x, y, size, detail, known ? t.sec : t.trace2);
    strokePath(i * 3 + 1, icon.accent, x, y, size, (outline + detail) / 2, known ? accent : t.trace2);
    strokePath(i * 3 + 2, icon.outline, x, y, size, outline, known ? t.ink : t.trace2);
}

void Canvas::icon(Icon which, float x, float y, float size, float stroke, Color c) {
    if (!dots_) strokePath(kResources * 3 + static_cast<int>(which), kLineIcon[static_cast<int>(which)], x, y, size, stroke, c);
}

void Canvas::appIcon(int resource, float x, float y, float size) {
    if (!dots_) return;
    const int px = static_cast<int>(std::lround(size * scale_));
    const HICON icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(resource), IMAGE_ICON, px, px, LR_DEFAULTCOLOR));
    if (!icon) return;
    DrawIconEx(dc_, static_cast<int>(std::lround(x * scale_)), static_cast<int>(std::lround(y * scale_)), icon, px, px, 0, nullptr, DI_NORMAL);
    GdiFlush();
    DestroyIcon(icon);
}

// ---- Text ------------------------------------------------------------------------------------

bool Canvas::makeLayout(const wchar_t* t, Style s, IDWriteTextLayout** out) {
    const UINT32 n = static_cast<UINT32>(wcslen(t));
    if (FAILED(dwrite_->CreateTextLayout(t, n, format_[static_cast<int>(s)].get(), 4000, 100, out))) return false;
    (*out)->SetTypography(tabular_.get(), {0, n});
    return true;
}

float Canvas::textWidth(const wchar_t* t, Style s) {
    Com<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS m{};
    return makeLayout(t, s, layout.put()) && SUCCEEDED(layout->GetMetrics(&m)) ? m.widthIncludingTrailingWhitespace : 0;
}

void Canvas::text(float x, float baseline, const wchar_t* t, Style s, Color c, Align a, float maxWidth) {
    if (dots_ || !*t) return;
    Com<IDWriteTextLayout> layout;
    if (!makeLayout(t, s, layout.put())) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    const bool cut = maxWidth > 0 && m.widthIncludingTrailingWhitespace > maxWidth;
    if (cut) {
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        Com<IDWriteInlineObject> dots;
        dwrite_->CreateEllipsisTrimmingSign(format_[static_cast<int>(s)].get(), dots.put());
        layout->SetTrimming(&trim, dots.get());
        layout->SetMaxWidth(maxWidth);
        m.widthIncludingTrailingWhitespace = maxWidth;
    }
    if (a == Align::Right) x -= m.widthIncludingTrailingWhitespace;
    if (a == Align::Center) x -= m.widthIncludingTrailingWhitespace / 2;
    if (onDrawn) onDrawn({x, baseline - ascent_[static_cast<int>(s)], m.widthIncludingTrailingWhitespace, m.height, t, cut});
    target_->DrawTextLayout({x, snap(baseline + shift_) - shift_ - ascent_[static_cast<int>(s)]}, layout.get(), brush(c), D2D1_DRAW_TEXT_OPTIONS_NONE);
}

} // namespace showme
