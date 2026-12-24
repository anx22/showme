#include "core/format.h"
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <iterator>

namespace showme {

bool english = false;

size_t Text::size() const { return wcslen(s); }

Text& Text::add(wchar_t c) {
    const size_t n = size();
    if (n + 1 < std::size(s)) { s[n] = c; s[n + 1] = 0; }
    return *this;
}

Text& Text::add(const wchar_t* t) {
    size_t n = size();
    while (*t && n + 1 < std::size(s)) s[n++] = *t++;
    s[n] = 0;
    return *this;
}

Text& Text::number(double v, int decimals) {
    if (!std::isfinite(v)) return add(L'\x2013');
    int64_t scale = 1;
    for (int i = 0; i < decimals; ++i) scale *= 10;
    int64_t n = std::llround(std::fabs(v) * static_cast<double>(scale));
    if (v < 0 && n != 0) add(L'\x2212');
    wchar_t digits[24];
    int len = 0;
    int64_t whole = n / scale;
    do { digits[len++] = static_cast<wchar_t>(L'0' + whole % 10); whole /= 10; } while (whole);
    while (len) {
        add(digits[--len]);
        if (len && len % 3 == 0) add(english ? L',' : L'.');
    }
    if (decimals > 0) {
        add(english ? L'.' : L',');
        int64_t rest = n % scale;
        for (int64_t d = scale / 10; d; d /= 10) add(static_cast<wchar_t>(L'0' + rest / d % 10));
    }
    return *this;
}

Text& Text::scaled(double v) {
    // Die Grenze gilt für den gerundeten Wert, sonst erschiene 9,96 als „10,0“.
    return number(v, std::fabs(v) < 9.95 && v != 0 ? 1 : 0);
}

Text& Text::percent(double v) { return number(v, 0); }

Text formatRate(double mb) {
    Text t;
    if (std::isfinite(mb) && mb >= 999.5) return t.number(mb / 1000, 1).add(L" GB/s");
    return t.scaled(mb).add(L" MB/s");
}

Text formatNet(double mbit) {
    Text t;
    if (std::isfinite(mbit) && mbit >= 999.5) {
        const double g = mbit / 1000;
        return t.number(g, std::fabs(g - std::round(g)) < 0.05 ? 0 : 1).add(L" Gbit/s");
    }
    return t.scaled(mbit).add(L" Mbit/s");
}

Text formatGb(double gib) {
    Text t;
    return t.number(gib, 1).add(L" GB");
}

Text formatAgo(int seconds) {
    Text t;
    return english ? t.add(formatDuration(seconds).c_str()).add(L" ago") : t.add(L"vor ").add(formatDuration(seconds).c_str());
}

Text formatDuration(int seconds) {
    Text t;
    if (seconds < 120) return t.number(seconds, 0).add(L" s");
    if (seconds < 7200) return t.number(seconds / 60, 0).add(L" min");
    return t.number(seconds / 3600, 0).add(L" h");
}

} // namespace showme
