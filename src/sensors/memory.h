#pragma once
#include "sensors/sensor.h"

namespace showme {

class MemorySensor {
public:
    void sample(Snapshot& s);
    void rebase() { prevTime_ = 0; }
private:
    ULONG prevReads_ = 0, prevWrites_ = 0;
    ULONGLONG prevTime_ = 0;
    bool pageFileKnown_ = false;
};

} // namespace showme
