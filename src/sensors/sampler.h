// Ein Messfaden, der sonst schläft. Bestimmt, wann was gemessen wird, und reicht Ergebnisse weiter.
#pragma once
#include "analysis/diagnosis.h"
#include "core/history.h"
#include "sensors/cpu.h"
#include "sensors/cpu_temp.h"
#include "sensors/disk.h"
#include "sensors/gpu.h"
#include "sensors/memory.h"
#include "sensors/network.h"
#include "sensors/processes.h"

namespace showme {

class Sampler {
public:
    explicit Sampler(const Thresholds& t);
    ~Sampler() { stop(); }

    // Nach jeder Messung geht `message` an `window`. Gezeichnet wird dort nur bei Bedarf.
    bool start(HWND window, UINT message);
    void stop();

    void setVisible(bool visible);      // Fenster offen: jede Sekunde, alle Engines, Prozesse, NVML
    void setPaused(bool paused);
    void setDisplayOff(bool off);       // Bildschirm aus: nur alle zehn Sekunden
    void setSuspended(bool suspended);  // Standby
    void setVendorAlways(bool always);  // NVML auch im Hintergrund (kostet rund 20 MB im Hilfsprozess)
    void configure(const Thresholds& t);
    void devicesChanged();
    bool paused() const { return paused_; }

    // Lesender Zugriff unter Sperre; `use` muss kurz sein.
    template <class F> void read(F&& use) {
        AcquireSRWLockShared(&lock_);
        use(snapshot_, history_, analyzer_, processes_);
        ReleaseSRWLockShared(&lock_);
    }

private:
    static DWORD WINAPI threadMain(void* self);
    void run();
    void measure();
    int interval() const;  // Sekunden, 0 = ruhen

    SRWLOCK lock_ = SRWLOCK_INIT;
    Snapshot snapshot_, work_;
    History history_;
    Analyzer analyzer_;
    ProcessScanner processes_;

    CpuSensor cpu_;
    CpuTemperature temperature_;
    MemorySensor memory_;
    GpuSensor gpu_;
    DiskSensor disk_;
    NetworkSensor network_;

    Handle thread_, wake_;
    HWND window_ = nullptr;
    UINT message_ = 0;
    volatile bool quit_ = false, visible_ = false, paused_ = false, displayOff_ = false, suspended_ = false, vendorAlways_ = false;
    volatile LONG devicesChanged_ = 0, reconfigure_ = 0, rebase_ = 0;
    Thresholds pending_;
    int64_t origin_ = 0, lastSlot_ = -1, lastProcess_ = -100, lastHealth_ = -100000, vendorUntil_ = -1, vendorIdleFrom_ = -100000;
    int processPasses_ = 0;
};

} // namespace showme
