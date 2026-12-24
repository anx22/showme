// Zeichenfläche der Fenster: ein DIB im Hauptspeicher, ganz ohne Grafikgerät.
// Punkte schreibt Show Me selbst in die Pixel, Linien und Text zeichnet Direct2D in Software darüber.
// Alle Maße sind DIP. Die Fläche existiert nur, solange ein Fenster offen ist.
#pragma once
#include <windows.h>
#include "ui/icons.h"
#include "ui/theme.h"

struct ID2D1DCRenderTarget;
struct ID2D1Factory;
struct ID2D1PathGeometry;
struct ID2D1SolidColorBrush;
struct ID2D1StrokeStyle;
struct IDWriteFactory6;
struct IDWriteFontCollection2;
struct IDWriteInMemoryFontFileLoader;
struct IDWriteTextFormat;
struct IDWriteTextLayout;
struct IDWriteTypography;

namespace showme {

template <class T> class Com {
public:
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p_) { T* t = p_; p_ = nullptr; t->Release(); } }
    T* get() const { return p_; }
    T** put() { reset(); return &p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
private:
    T* p_ = nullptr;
};

enum class Style : uint8_t { Name, Value, ValueCause, Unit, UnitCause, Small, Title, Body, BodyBold, Head, Node, NodeCause, Count };
enum class Align : uint8_t { Left, Right, Center };

struct Point { float x, y; };
struct Dash { float on = 0, off = 0; };

class Canvas {
public:
    Canvas();
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    // Legt Fläche und Zeichenwerkzeuge für diese Pixelgröße an. Erneuter Aufruf wechselt Größe oder DPI.
    bool open(int width, int height, float dpi);
    void close();
    bool isOpen() const { return target_.get() != nullptr; }

    // `draw` läuft zweimal: erst entstehen Flächen und Punkte, dann Linien und Text darüber.
    template <class F> bool frame(Color background, F&& draw) {
        beginDots(background);
        draw();
        if (!beginInk()) return false;
        draw();
        return endInk();
    }
    bool firstPass() const { return dots_; }

    // Verschiebt alles Folgende um `dy` und beschneidet es auf die Höhe zwischen `top` und `bottom`.
    void scrollBegin(float dy, float top, float bottom);
    void scrollEnd();

    // Nur für die Layoutprüfung in tools/preview.cpp: meldet jeden gezeichneten Text und jede Fläche.
    struct Drawn { float x, y, w, h; const wchar_t* text; bool cut; };
    void (*onDrawn)(const Drawn&) = nullptr;

    // Erster Durchgang
    void fill(float x, float y, float w, float h, Color c);
    void dot(float x, float y, float r, Color c, float alpha = 1);

    // Zweiter Durchgang
    void rect(float x, float y, float w, float h, Color c, float radius = 0, float alpha = 1);
    void frameRect(float x, float y, float w, float h, float stroke, Color c, float radius = 0);
    void line(float x1, float y1, float x2, float y2, float stroke, Color c, Dash dash = {});
    void polyline(const Point* p, int n, float stroke, Color c, Dash dash = {});
    void circle(float x, float y, float r, float stroke, Color c);
    void disc(float x, float y, float r, Color c);
    void text(float x, float baseline, const wchar_t* t, Style s, Color c, Align a = Align::Left, float maxWidth = 0);
    float textWidth(const wchar_t* t, Style s);

    // Ressourcen-Icon ab 32 DIP. Ohne Messwert erscheinen alle Ebenen in trace2.
    void resourceIcon(Resource r, float x, float y, float size, Color accent, bool known, const Theme& t);
    void icon(Icon i, float x, float y, float size, float stroke, Color c);

    // App-Icon aus den Ressourcen, einziges Bild im Fenster.
    void appIcon(int resource, float x, float y, float size);

    HDC dc() const { return dc_; }
    int width() const { return width_; }
    int height() const { return height_; }
    float scale() const { return scale_; }
    const uint32_t* pixels() const { return pixels_; }

private:
    void beginDots(Color background);
    bool beginInk();
    bool endInk();
    bool openText();
    bool makeLayout(const wchar_t* t, Style s, IDWriteTextLayout** out);
    ID2D1PathGeometry* path(int slot, const wchar_t* data);
    void strokePath(int slot, const wchar_t* data, float x, float y, float size, float stroke, Color c);
    void resetTransform();
    float snap(float v) const;
    ID2D1SolidColorBrush* brush(Color c, float alpha = 1);

    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ before_ = nullptr;
    uint32_t* pixels_ = nullptr;
    int width_ = 0, height_ = 0;
    float scale_ = 1;
    bool dots_ = false, clipped_ = false;
    float shift_ = 0, clipTop_ = 0, clipBottom_ = 0;

    static constexpr int kStyles = static_cast<int>(Style::Count);
    static constexpr int kPaths = kResources * 3 + static_cast<int>(Icon::Count);
    Com<ID2D1Factory> d2d_;
    Com<ID2D1DCRenderTarget> target_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<ID2D1PathGeometry> path_[kPaths];
    Com<ID2D1StrokeStyle> round_;
    Com<IDWriteFactory6> dwrite_;
    Com<IDWriteInMemoryFontFileLoader> loader_;
    Com<IDWriteFontCollection2> fonts_;
    Com<IDWriteTypography> tabular_;
    Com<IDWriteTextFormat> format_[kStyles];
    float ascent_[kStyles]{};
};

// Archivo aus den Ressourcen der EXE; ohne Schrift gilt Segoe UI Variable.
struct FontData { const void* data = nullptr; uint32_t size = 0; };
FontData embeddedFont();

} // namespace showme
