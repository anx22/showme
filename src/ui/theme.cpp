#include "ui/theme.h"
#include <windows.h>

namespace showme {

const Theme kDark{0x17191A, 0x1F2223, 0xF0EEE8, 0xA3A6A5, 0x34383A, 0x3E4345, 0x7C5CF0, 0x1FA696, 0xB9F0E6, 0xC9C7C0,
                  0x34383A, 0x2C3032, 0x454A4C, 0x7F8483, 0xF0B03F, 0xF0B03F, 0xFF7A6B};
const Theme kLight{0xECEBE7, 0xE1E0DB, 0x17191A, 0x55585A, 0xCFCEC8, 0xB9BAB6, 0x6A4BDC, 0x0D8273, 0x17191A, 0x4A4E50,
                   0xCFCEC8, 0xD5D4CE, 0xBDBCB6, 0x7A7D7E, 0x8A5200, 0xBD7000, 0xB3261E};

namespace {

bool personalize(const wchar_t* name) {
    DWORD value = 1, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value != 0;
}

bool highContrast() {
    HIGHCONTRASTW hc{sizeof(hc), 0, nullptr};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}

Color system(int index) {
    const COLORREF c = GetSysColor(index);
    return static_cast<Color>(GetRValue(c)) << 16 | static_cast<Color>(GetGValue(c)) << 8 | GetBValue(c);
}

} // namespace

Theme highContrastTheme() {
    const Color bg = system(COLOR_WINDOW), ink = system(COLOR_WINDOWTEXT), dim = system(COLOR_GRAYTEXT), mark = system(COLOR_HIGHLIGHT);
    return {bg, bg, ink, dim, dim, ink, ink, ink, dim, ink, dim, dim, dim, dim, mark, mark, mark};
}

Theme windowTheme() {
    if (highContrast()) return highContrastTheme();
    return personalize(L"AppsUseLightTheme") ? kLight : kDark;
}

bool taskbarIsLight() { return personalize(L"SystemUsesLightTheme"); }

} // namespace showme
