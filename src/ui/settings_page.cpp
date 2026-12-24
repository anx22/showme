// Einstellungen: eine Seite, jede Änderung gilt sofort.
#include "ui/view.h"
#include <algorithm>
#include "ui/resource.h"

namespace showme {

void Painter::settings(const Settings& s, bool autostart) {
    auto hot = [&](int id) { return state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == id; };
    element(10, 14, 32, 32, act::kBack, L"Zurück zur Übersicht");
    if (hot(act::kBack)) c.fill(10, 14, 32, 32, t.well);
    c.icon(Icon::Back, 16, 20, 20, 1.25f, t.ink);
    c.text(54, 36, L"Einstellungen", Style::Head, t.ink);

    c.text(20, 76, L"App-Icon", Style::BodyBold, t.ink);
    constexpr const wchar_t* names[] = {L"Chip", L"Leiterbahn", L"Auge", L"Engstelle"};
    for (int i = 0; i < 4; ++i) {
        const float x = 26 + 80 * static_cast<float>(i);
        if (Element* q = element(x - 6, 88, 76, 94, act::kAppIcon + i, names[i])) q->selected = s.appIcon == i;
        c.appIcon(IDI_CHIP + i, x, 94, 64);
        if (s.appIcon == i) c.frameRect(x - 6, 88, 76, 76, 2, t.ink, 16);
        c.text(x + 32, 178, names[i], Style::Small, s.appIcon == i ? t.ink : t.sec, Align::Center);
    }

    float y = 212;
    auto toggle = [&](const wchar_t* name, const wchar_t* hint, int id, bool on) {
        if (Element* q = element(12, y - 20, 456, 34, id, name)) { q->selected = on; q->value.add(on ? L"ein" : L"aus"); }
        if (hot(id)) c.fill(12, y - 20, 456, 34, t.well);
        c.text(20, y, name, Style::Body, t.ink);
        c.text(408, y, hint, Style::Small, t.sec, Align::Right);
        if (on) c.rect(424, y - 13, 36, 18, t.ink, 9); else c.frameRect(424, y - 13, 36, 18, 1, t.trace2, 9);
        c.disc(on ? 451.f : 433.f, y - 4, 5.5f, on ? t.bg : t.trace2);
        y += 34;
    };
    toggle(L"Mit Windows starten", L"", act::kAutostart, autostart);
    toggle(L"Kritische Befunde melden", L"einmal je Befund", act::kNotify, s.notify);
    toggle(L"NVIDIA-Werte im Hintergrund", L"kostet rund 20 MB", act::kVendor, s.vendorAlways);

    c.text(20, y, L"Weitere Symbole", Style::Body, t.ink);
    constexpr Resource extra[] = {Resource::Cpu, Resource::Gpu, Resource::Vram, Resource::Ram, Resource::Disk, Resource::Net};
    constexpr const wchar_t* brief[] = {L"CPU", L"GPU", L"VRAM", L"RAM", L"Disk", L"Netz"};
    for (int i = 0; i < 6; ++i) {
        const int bit = static_cast<int>(extra[i]);
        const bool on = s.extraIcons >> bit & 1;
        const float x = 164 + 50 * static_cast<float>(i);
        if (Element* q = element(x, y - 16, 46, 24, act::kExtra + bit, resourceName(extra[i]))) q->selected = on;
        if (on) c.rect(x, y - 16, 46, 24, t.ink, 4); else c.frameRect(x, y - 16, 46, 24, 1, hot(act::kExtra + bit) ? t.ink : t.trace2, 4);
        c.text(x + 23, y, brief[i], Style::Small, on ? t.bg : t.ink, Align::Center);
    }
    y += 34;

    Settings copy = s;
    const struct { const wchar_t* name; const wchar_t* unit; } rows[] = {{L"Internet laden", L"Mbit/s"}, {L"Internet senden", L"Mbit/s"},
                                                                        {L"VRAM gilt als voll ab", L"%"}, {L"Commit gilt als knapp ab", L"%"}, {L"GPU prüfen ab", L"°C"}};
    for (int i = 0; i < static_cast<int>(Step::Count); ++i) {
        const float v = stepValue(copy, static_cast<Step>(i));
        Text value;
        if (i < 2 && v <= 0) value.add(L"wie Verbindung"); else value.number(v, 0).add(L"\u00a0").add(rows[i].unit);
        c.text(20, y, rows[i].name, Style::Body, t.ink);
        c.text(378, y, value.c_str(), Style::Body, t.ink, Align::Center);
        for (int more = 0; more < 2; ++more) {
            const float x = more ? 436.f : 296.f;
            const int id = act::kStep + 2 * i + more;
            Text name;
            name.add(rows[i].name).add(more ? L" erhöhen" : L" senken");
            if (Element* q = element(x, y - 16, 24, 24, id, name.c_str())) q->value = value;
            c.frameRect(x, y - 16, 24, 24, 1, hot(id) ? t.ink : t.trace2, 4);
            c.line(x + 7.5f, y - 4, x + 16.5f, y - 4, 1.25f, t.ink);
            if (more) c.line(x + 12, y - 8.5f, x + 12, y + 0.5f, 1.25f, t.ink);
        }
        y += 28;
    }
    c.fill(0, 504, kQuickSize.w, kQuickSize.h - 504, t.well);
    c.text(20, 526, L"Show Me " SHOWME_VERSION L", GPL-3.0. Keine Telemetrie.", Style::Small, t.sec);
}

} // namespace showme
