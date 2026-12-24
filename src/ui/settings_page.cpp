// Einstellungen: eine Seite, jede Änderung gilt sofort.
#include "ui/view.h"
#include <algorithm>
#include "ui/resource.h"

namespace showme {

void Painter::settings(const Settings& s, bool autostart, TempSetting temperature, bool nvidia) {
    auto hot = [&](int id) { return state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == id; };
    element(10, 14, 32, 32, act::kBack, tr(L"Zurück zur Übersicht", L"Back to overview"));
    if (hot(act::kBack)) c.fill(10, 14, 32, 32, t.well);
    c.icon(Icon::Back, 16, 20, 20, 1.25f, t.ink);
    c.text(54, 36, tr(L"Einstellungen", L"Settings"), Style::Head, t.ink);

    textLink(460, 34, 160, state.undo ? tr(L"Rückgängig", L"Undo") : tr(L"Grenzwerte zurücksetzen", L"Reset limits"), act::kDefaults);

    c.text(20, 76, tr(L"App-Icon", L"App icon"), Style::BodyBold, t.ink);
    const wchar_t* const names[] = {L"Chip", tr(L"Leiterbahn", L"Trace"), tr(L"Auge", L"Eye"), tr(L"Engstelle", L"Bottleneck")};
    for (int i = 0; i < 4; ++i) {
        const float x = 26 + 80 * static_cast<float>(i);
        if (Element* q = element(x - 6, 88, 76, 94, act::kAppIcon + i, names[i])) q->selected = s.appIcon == i;
        c.appIcon(IDI_CHIP + i, x, 94, 64);
        if (s.appIcon == i) c.frameRect(x - 6, 88, 76, 76, 2, t.ink, 16);
        c.text(x + 32, 178, names[i], Style::Small, s.appIcon == i ? t.ink : t.sec, Align::Center);
    }

    float y = 212;
    auto toggle = [&](const wchar_t* name, const wchar_t* hint, int id, bool on, bool possible = true, int link = -1) {
        if (Element* q = element(12, y - 20, 456, 34, id, name)) { q->selected = on; q->off = !possible; q->value.add(!possible ? hint : on ? tr(L"ein", L"on") : tr(L"aus", L"off")); }
        if (possible && hot(id)) c.fill(12, y - 20, 456, 34, t.well);
        c.text(20, y, name, Style::Body, possible ? t.ink : t.sec);
        const float right = possible ? 408.f : 460.f;
        if (link >= 0) textLink(right, y, 190, hint, link); else c.text(right, y, hint, Style::Small, t.sec, Align::Right);
        if (possible) {
            if (on) c.rect(424, y - 13, 36, 18, t.ink, 9); else c.frameRect(424, y - 13, 36, 18, 1, t.trace2, 9);
            c.disc(on ? 451.f : 433.f, y - 4, 5.5f, on ? t.bg : t.trace2);
        }
        y += 34;
    };
    toggle(tr(L"Mit Windows starten", L"Start with Windows"), L"", act::kAutostart, autostart);
    toggle(tr(L"Kritische Befunde melden", L"Notify about critical findings"), tr(L"einmal je Befund", L"once per finding"), act::kNotify, s.notify);
    toggle(tr(L"NVIDIA-Werte im Hintergrund", L"NVIDIA readings in background"), nvidia ? tr(L"kostet rund 20 MB", L"uses about 20 MB") : tr(L"keine NVIDIA-Karte", L"no NVIDIA card"), act::kVendor, s.vendorAlways, nvidia);
    const bool measuring = temperature == TempSetting::On || temperature == TempSetting::Outdated;
    toggle(tr(L"CPU-Temperatur", L"CPU temperature"),
           temperature == TempSetting::NoPawnIo ? tr(L"braucht PawnIO, Website öffnen", L"needs PawnIO, open website")
           : temperature == TempSetting::Unsupported ? tr(L"nur mit AMD Ryzen", L"AMD Ryzen only")
           : temperature == TempSetting::Outdated ? tr(L"Dienst aktualisieren", L"Update the service")
           : measuring ? tr(L"läuft als Windows-Dienst", L"runs as a Windows service")
                : tr(L"richtet einen Windows-Dienst ein", L"sets up a Windows service"),
           act::kCpuTemp, measuring, measuring || temperature == TempSetting::Off,
           temperature == TempSetting::NoPawnIo ? act::kPawnIo : temperature == TempSetting::Outdated ? act::kCpuTempRenew : -1);

    c.text(20, y, tr(L"Weitere Symbole", L"More icons"), Style::Body, t.ink);
    constexpr Resource extra[] = {Resource::Cpu, Resource::Gpu, Resource::Vram, Resource::Ram, Resource::Disk, Resource::Net};
    const wchar_t* const brief[] = {L"CPU", L"GPU", L"VRAM", L"RAM", L"Disk", tr(L"Netz", L"Net")};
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
    const struct { const wchar_t* name; const wchar_t* unit; } rows[] = {{tr(L"Internet laden", L"Internet download"), L"Mbit/s"}, {tr(L"Internet senden", L"Internet upload"), L"Mbit/s"},
                                                                        {tr(L"VRAM gilt als voll ab", L"VRAM counts as full from"), L""}, {tr(L"Speicherzusage (Commit) knapp ab", L"Memory commit counts as low from"), L""}, {tr(L"GPU-Drosselung prüfen ab", L"Check GPU throttling from"), L"°C"}};
    for (int i = 0; i < static_cast<int>(Step::Count); ++i) {
        const float v = stepValue(copy, static_cast<Step>(i));
        Text value;
        if (i < 2 && v <= 0) value.add(tr(L"wie Verbindung", L"same as link")); else value.number(v, 0).add(i == 2 || i == 3 ? percentSign() : L"\u00a0").add(rows[i].unit);
        c.text(20, y, rows[i].name, Style::Body, t.ink);
        c.text(378, y, value.c_str(), Style::Body, t.ink, Align::Center);
        for (int more = 0; more < 2; ++more) {
            const float x = more ? 436.f : 296.f;
            const int id = act::kStep + 2 * i + more;
            Text name;
            name.add(rows[i].name).add(more ? tr(L" erhöhen", L" increase") : tr(L" senken", L" decrease"));
            if (Element* q = element(x, y - 16, 24, 24, id, name.c_str())) q->value = value;
            c.frameRect(x, y - 16, 24, 24, 1, hot(id) ? t.ink : t.trace2, 4);
            c.line(x + 7.5f, y - 4, x + 16.5f, y - 4, 1.25f, t.ink);
            if (more) c.line(x + 12, y - 8.5f, x + 12, y + 0.5f, 1.25f, t.ink);
        }
        y += 28;
    }
    c.text(20, y, tr(L"Sprache", L"Language"), Style::Body, t.ink);
    const wchar_t* const languages[] = {tr(L"automatisch", L"automatic"), L"Deutsch", L"English"};
    for (int i = 0; i < 3; ++i) {
        const float w = i ? 68.f : 92.f, x = i == 0 ? 224.f : 248 + 72 * static_cast<float>(i);
        const bool on = s.language == i;
        if (Element* q = element(x, y - 16, w, 24, act::kLanguage + i, languages[i])) q->selected = on;
        if (on) c.rect(x, y - 16, w, 24, t.ink, 4); else c.frameRect(x, y - 16, w, 24, 1, hot(act::kLanguage + i) ? t.ink : t.trace2, 4);
        c.text(x + w / 2, y, languages[i], Style::Small, on ? t.bg : t.ink, Align::Center);
    }

    c.fill(0, kSettingsSize.h - 36, kSettingsSize.w, 36, t.well);
    c.text(20, kSettingsSize.h - 14, tr(L"Show Me " SHOWME_VERSION L", GPL-3.0. Keine Telemetrie.", L"Show Me " SHOWME_VERSION L", GPL-3.0. No telemetry."), Style::Small, t.sec);
    textLink(460, kSettingsSize.h - 14, 160, state.copied ? tr(L"Kopiert", L"Copied") : tr(L"Systemangaben kopieren", L"Copy system details"), act::kCopyInfo);
}

} // namespace showme
