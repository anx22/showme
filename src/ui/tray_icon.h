// Tray-Icon: Piktogramm der bestimmenden Ressource auf dem Pixelraster, dazu die Wahl dieser Ressource.
#pragma once
#include <windows.h>
#include "analysis/diagnosis.h"
#include "ui/icons.h"
#include "ui/theme.h"

namespace showme {

enum class TrayState : uint8_t { Normal, Warning, Critical, Paused, Missing };

struct TrayPicture {
    static constexpr int kMaxSize = 64;
    int size = 0;
    uint32_t pixel[kMaxSize * kMaxSize]{};  // vormultipliziertes BGRA
    void draw(int size, Resource r, float percent, TrayState state, const Theme& theme);
    HICON icon() const;
};

// Netz: Anteil an der eingestellten Internetbandbreite, sonst an der Verbindung.
float trayLoad(const Snapshot& s, const History& h, Resource r, const Thresholds& limits);

// Wechselt erst, wenn eine andere Ressource drei Sekunden lang mindestens zehn Punkte höher liegt.
class Dominant {
public:
    Resource update(const Snapshot& s, const History& h, const Diagnosis& d, const Thresholds& limits);
private:
    Resource now_ = Resource::Cpu, rival_ = Resource::Count;
    int64_t rivalSince_ = 0;
};

} // namespace showme
