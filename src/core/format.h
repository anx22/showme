// Sprache und Zahlendarstellung ohne Heap. Deutsch 1.234,5 und 98 %, englisch 1,234.5 und 98%.
#pragma once
#include <cstddef>

namespace showme {

extern bool english;  // gesetzt durch Settings::applyLanguage, gelesen nur beim Zeichnen
inline const wchar_t* tr(const wchar_t* german, const wchar_t* englishText) { return english ? englishText : german; }
inline const wchar_t* percentSign() { return tr(L"\u00a0%", L"%"); }

struct Text {
    wchar_t s[160]{};
    const wchar_t* c_str() const { return s; }
    size_t size() const;
    Text& add(const wchar_t* t);
    Text& add(wchar_t c);
    Text& number(double v, int decimals);  // fehlender Wert: „–“
    Text& scaled(double v);                // < 10 eine Nachkommastelle, ab 10 keine
    Text& percent(double v);               // ganzzahlig, ohne Zeichen
};

Text formatRate(double megabytesPerSecond);  // „310 MB/s“, „1,2 GB/s“
Text formatNet(double megabitsPerSecond);    // „42 Mbit/s“, „2,5 Gbit/s“
Text formatGb(double gib);                   // „78,2 GB“
Text formatAgo(int seconds);                 // „vor 22 s“, „22 s ago“
Text formatDuration(int seconds);            // „22 s“, „3 min“

} // namespace showme
