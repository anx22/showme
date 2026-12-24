// Icon-Geometrie im 24er Raster, als SVG-Pfade. Reine Daten, gezeichnet wird in canvas.cpp und tray_icon.cpp.
#pragma once
#include <cstdint>

namespace showme {

enum class Resource : uint8_t { Cpu, Gpu, Vram, Ram, Pcie, Disk, Net, Count };
inline constexpr int kResources = static_cast<int>(Resource::Count);

// Große Ressourcen-Icons: Umriss, Details und Akzent in der Farbe der Ressource. Icons zeigen nie einen Messwert.
struct ResourceIcon { const wchar_t *outline, *detail, *accent; };
extern const ResourceIcon kResourceIcon[kResources];

// Kleine, einfarbige Icons bis 24 DIP; die ersten sieben entsprechen Resource.
enum class Icon : uint8_t { Cpu, Gpu, Vram, Ram, Pcie, Disk, Net, Temp, Power, Clock, Proc, Fan, Engine, Copy, Encode, Controller, Warn, Pause, Off, Back, Count };
extern const wchar_t* const kLineIcon[static_cast<int>(Icon::Count)];

} // namespace showme
