// Einstellungen des Benutzers. Geschrieben wird nur, wenn sich etwas ändert.
#pragma once
#include "analysis/diagnosis.h"

namespace showme {

struct Settings {
    int appIcon = 0;             // 0..3
    bool vendorAlways = false;   // NVIDIA-Werte auch ohne offenes Fenster
    bool notify = true;          // kritische Befunde melden
    uint32_t extraIcons = 0;     // Bit je Resource: zusätzliches Tray-Icon
    int language = 0;            // 0 wie Windows, 1 Deutsch, 2 Englisch
    Thresholds limits;

    bool load();                 // false: noch keine Datei, also der erste Start
    bool save() const;
    void applyLanguage() const;  // wie Windows: Deutsch bei deutscher Anzeigesprache, sonst Englisch
};

// ShowMe.ini neben der EXE (portabel), sonst unter %LOCALAPPDATA%\ShowMe.
bool autostartEnabled();
bool setAutostart(bool on);
// Wurde die EXE verschoben, zeigt der Eintrag ins Leere; dann gilt er für den neuen Ort.
void repairAutostart();
bool autostartTargetGone(const wchar_t* command);

// Die Stepper der Einstellungsseite: feste Stufen, damit kein Eingabefeld nötig ist.
enum class Step : uint8_t { InternetDown, InternetUp, Vram, Commit, GpuHot, Count };
float& stepValue(Settings& s, Step which);
float stepped(Step which, float now, int direction);

} // namespace showme
