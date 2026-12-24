// Die Seiten des Fensters. Jede Seite zeichnet sich und meldet dabei ihre bedienbaren Elemente;
// Maus, Tastatur und Bildschirmleser nutzen dieselbe Liste.
#pragma once
#include "core/settings.h"
#include "sensors/cpu_temp.h"
#include "ui/canvas.h"
#include "ui/model.h"

namespace showme {

enum class Page : uint8_t { Quick, Detail, Settings };

// Kennungen der Elemente
namespace act {
inline constexpr int kOpen = 0;          // + Resource
inline constexpr int kBack = 100, kMinute = 101, kTenMinutes = 102, kSettings = 103;
inline constexpr int kDisk = 200, kNet = 240;
inline constexpr int kAppIcon = 300;     // + 0..3
inline constexpr int kAutostart = 310, kVendor = 311, kNotify = 312, kCpuTemp = 313, kCpuTempRenew = 314, kPawnIo = 315, kDefaults = 316, kCopyInfo = 317;
inline constexpr int kExtra = 320;       // + Resource
inline constexpr int kLanguage = 360;    // + 0..2
inline constexpr int kStep = 340;        // + 2 * Stepper + (1 = mehr)
inline constexpr int kInfo = 1000;       // ab hier nur Text für Bildschirmleser, nicht bedienbar
}

struct Element {
    float x, y, w, h;
    int id;
    Text name, value;
    bool selected;
    bool off = false;      // sichtbar, aber gerade nicht bedienbar
    float under = 0;       // darüber liegt der feste Kopf, dort zählt es nicht als getroffen
};

struct Elements {
    static constexpr int kMax = 96;
    Element item[kMax];
    int count = 0;
    Element* add(float x, float y, float w, float h, int id, const wchar_t* name);
    int hit(float x, float y, bool texts = false) const;
    int find(int id) const;
};

struct ViewState {
    Page page = Page::Quick;
    Resource resource = Resource::Gpu;
    bool tenMinutes = false;
    bool welcome = false;    // erster Start: Hinweis statt Befund, solange nichts vorliegt
    Focus focus;             // Laufwerk und Adapter im Bild
    bool pinnedDisk = false, pinnedNet = false;  // vom Benutzer gewählt
    int hover = -1;          // Element unter dem Zeiger
    int keyboard = -1;       // Element mit Tastaturfokus
    int column = -1;         // Säule unter dem Zeiger, 0 = jüngste
    bool undo = false;       // Grenzwerte gerade zurückgesetzt, derselbe Klick holt die alten wieder
    bool copied = false;     // Systemangaben liegen in der Zwischenablage
    float mouseX = -1, mouseY = -1;
    float scroll = 0;
};

struct Size { float w, h; };

struct Painter {
    Canvas& c;
    const Theme& t;
    Elements& e;
    ViewState& state;
    float dy = 0;            // Verschiebung des scrollenden Teils, damit Elemente richtig liegen
    float under = 0;         // bis hier verdeckt der feste Kopf den scrollenden Teil

    // Säulenfeld aus Punkten: `value(back)` liefert 0..100 oder NaN. (x, y) ist die Mitte des Punkts unten links.
    template <class F> void columns(float x, float y, int n, int rows, float stepX, float stepY, float radius, Color color, F&& value);
    void columnDot(float x, float y, float v, int row, int rows, float radius, Color color);
    void cells(float x, float y, float w, float h, int n, float filled, Color color, bool known);
    // Leitung mit Pfeil am Ende. Wie viel fließt, sagen Zahl, Balken und Verlauf; die Linie sagt nur, ob etwas fließt.
    void link(const Point* p, int n, float percent);
    void levels(float x, float y, int n, float step, Color color, const float* value);  // fünf Stufen je Punkt
    void noMeasure(float x1, float y, float x2);  // Verbindung, für die es keinen Messwert gibt
    void bar(float x, float y, float w, float h, float percent, Color color);
    void percentValue(float right, float baseline, float v, bool cause, bool critical);
    void focusRing(const Element& e);

    void quick(const Reading& r);
    void detail(const Reading& r);
    void settings(const Settings& s, bool autostart, TempSetting temperature, bool nvidia);
    Element* element(float x, float y, float w, float h, int id, const wchar_t* name);
    void say(float x, float y, float w, float h, const wchar_t* name, const wchar_t* value = L"");  // Text für Bildschirmleser
    void textLink(float right, float y, float w, const wchar_t* text, int id);                       // unterstrichen, bedienbar
};

inline constexpr Size kQuickSize{480, 540};
inline constexpr float kLastLine = 380;                  // Platz der dritten Zeile neben dem Weg zu den Einstellungen
inline constexpr Size kSettingsSize{480, 576};
inline constexpr float kDetailFieldTop = 232, kDetailFieldBottom = 312;  // Hauptverlauf, x 20 bis 320
Size detailSize(const Reading& r, Resource res);
int hoverColumn(const ViewState& s, const Elements& e);  // Zeiger -> Säule der Quick View

Color dataColor(const Theme& t, Resource r);
int cellUnit(double totalGb, int maxCells);              // GB je Zelle, Zweierpotenz

template <class F> void Painter::columns(float x, float y, int n, int rows, float stepX, float stepY, float radius, Color color, F&& value) {
    if (!c.firstPass()) {
        for (int k = 0; k < n; ++k)
            if (!has(value(n - 1 - k))) c.circle(x + static_cast<float>(k) * stepX, y, radius * 0.8f, 0.75f, t.trace2);
        return;
    }
    for (int k = 0; k < n; ++k) {
        const float v = value(n - 1 - k);
        for (int row = has(v) ? 0 : 1; row < rows; ++row)
            columnDot(x + static_cast<float>(k) * stepX, y - static_cast<float>(row) * stepY, has(v) ? v : 0, row, rows, radius, color);
    }
}

} // namespace showme
