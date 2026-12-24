// Einstellungen des Benutzers. Geschrieben wird nur, wenn sich etwas ändert.
#pragma once
#include "analysis/diagnosis.h"

namespace showme {

struct Settings {
    int appIcon = 0;             // 0..3
    bool vendorAlways = false;   // NVIDIA-Werte auch ohne offenes Fenster
    bool notify = true;          // kritische Befunde melden
    uint32_t extraIcons = 0;     // Bit je Resource: zusätzliches Tray-Icon
    Thresholds limits;

    void load();
    bool save() const;
};

// ShowMe.ini neben der EXE (portabel), sonst unter %LOCALAPPDATA%\ShowMe.
bool autostartEnabled();
bool setAutostart(bool on);

// Die Stepper der Einstellungsseite: feste Stufen, damit kein Eingabefeld nötig ist.
enum class Step : uint8_t { InternetDown, InternetUp, Vram, Commit, GpuHot, Count };
float& stepValue(Settings& s, Step which);
float stepped(Step which, float now, int direction);

} // namespace showme
