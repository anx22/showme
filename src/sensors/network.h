#pragma once
#include "sensors/sensor.h"

namespace showme {

// Gezählt wird nur am physischen Adapter. VPN- und Tunnelverkehr läuft ohnehin durch ihn hindurch;
// Tunnel erscheinen getrennt und gehen in keine Summe ein.
class NetworkSensor {
public:
    ~NetworkSensor();
    void init();
    void sample(Snapshot& s);
    void rebase();

private:
    void scan(Snapshot& s);

    struct State {
        ULONGLONG in = 0, out = 0, errors = 0, discards = 0, packets = 0, time = 0;
        ULONGLONG errorsBase = 0, discardsBase = 0;
        bool primed = false;
    };
    State state_[kMaxNets];
    HANDLE notification_ = nullptr;
    volatile LONG scan_ = 1;
};

} // namespace showme
