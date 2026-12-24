#pragma once
#include "sensors/perflib.h"
#include "sensors/sensor.h"

namespace showme {

class CpuSensor {
public:
    void init(CpuInfo& info);
    void sample(Snapshot& s);       // Last und Takt
    void samplePower(Snapshot& s);  // getrennt, weil der Treiber den Abruf warten lässt
    void rebase();  // nach Standby: nächste Messung ist wieder die erste

private:
    void sampleLoad(Snapshot& s);
    void sampleClock(Snapshot& s);

    struct Times { ULONGLONG idle, total; };
    Times prev_[kMaxCpus]{};
    int prevCount_ = 0;

    PerfQuery clock_, energy_;
    ULONGLONG perf_[2]{}, util_[2]{};   // Zähler und Basis des letzten Abrufs
    bool clockPrimed_ = false;
    ULONGLONG energyPrev_ = 0, energyTime_ = 0;
    int clockFailures_ = 0, energyFailures_ = 0;
};

} // namespace showme
