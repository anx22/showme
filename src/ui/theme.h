// Farben und Hell/Dunkel-Erkennung. Farbe trägt Bedeutung: Violett rechnet, Petrol speichert,
// Bernstein und Rot melden einen Befund. Alles andere bleibt neutral.
#pragma once
#include <cstdint>

namespace showme {

using Color = uint32_t;  // 0xRRGGBB

struct Theme {
    Color bg, well, ink, sec, hair, line, compute, memory, memory2, io, track, ghost, ghostDot, trace2, warnText, warnFill, crit;
};

extern const Theme kDark, kLight;

Theme highContrastTheme();
Theme windowTheme();        // folgt AppsUseLightTheme oder dem Hochkontrastmodus
bool taskbarIsLight();      // folgt SystemUsesLightTheme

} // namespace showme
