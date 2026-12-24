#pragma once
#include "sensors/sensor.h"

namespace showme {

// Alle Abfragen laufen über Handles ohne Lese- oder Schreibrecht. Sie brauchen keine Adminrechte,
// lesen keine Daten vom Medium und wecken schlafende Festplatten nicht auf.
class DiskSensor {
public:
    void sample(Snapshot& s);
    void requestScan() { scan_ = true; }          // nach An- oder Abstecken eines Geräts
    void sampleHealth(Snapshot& s);               // Temperatur und SMART, nur Halbleiterlaufwerke
    static bool nearlyHot(const Snapshot& s);     // höchstens zehn Grad unter der kritischen Temperatur
    static void sampleFreeSpace(Snapshot& s);     // nur bei geöffnetem Fenster
    void rebase();

private:
    void scan(Snapshot& s);
    struct State {
        Handle handle;                            // bleibt offen, außer bei abziehbaren Geräten
        int number = -1;
        ULONGLONG serial = 0;                     // erkennt ein anderes Gerät unter derselben Nummer
        bool primed = false;
        LONGLONG read = 0, write = 0, readTime = 0, writeTime = 0, idle = 0, query = 0;
        DWORD ops = 0;
    };
    State state_[kMaxDisks];
    bool scan_ = true;
};

} // namespace showme
