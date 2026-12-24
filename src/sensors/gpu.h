#pragma once
#include "sensors/nvidia.h"
#include "sensors/sensor.h"

namespace showme {

// Grundwerte kommen vom Windows-Grafikkernel (D3DKMT) und funktionieren mit jedem Hersteller.
// Taktung, PCIe-Durchsatz, Grenzen und Drosselgründe liefert zusätzlich NVML, wenn verlangt.
class GpuSensor {
public:
    ~GpuSensor() { release(); }
    void sample(Snapshot& s, bool allEngines);
    void rebase();

    void vendorStart();         // NVML-Hilfsprozess anfordern
    void vendorStop() { nvidia_.stop(); wanted_ = false; }
    void vendorPace(LONG ms) { nvidia_.pace(ms); pace_ = static_cast<ULONGLONG>(ms); }
    bool vendorWanted() const { return wanted_; }
    const LUID& luid() const { return luid_; }

private:
    bool attach(GpuInfo& info);
    void release();
    void lost(GpuInfo& info);   // Adapter weg: nichts von ihm gilt weiter
    void sampleEngines(Snapshot& s, bool all);
    void sampleMemory(Snapshot& s);
    void sampleVendor(Snapshot& s);

    static constexpr int kMaxNodes = 64;
    enum class Kind : uint8_t { Ignored, Graphics, Compute, Copy, Encode, Decode };
    struct Node { Kind kind; bool busy; ULONGLONG running, time; float load; };

    UINT adapter_ = 0;
    LUID luid_{};
    uint32_t bus_ = 0, device_ = 0;
    bool isNvidia_ = false;
    Node nodes_[kMaxNodes]{};
    ULONG nodeCount_ = 0, segmentCount_ = 0;
    unsigned tick_ = 0;
    ULONGLONG retryAt_ = 0;

    NvidiaHelper nvidia_;
    bool wanted_ = false;
    ULONGLONG pace_ = 1000;
    ULONGLONG vendorRetryAt_ = 0, vendorStarted_ = 0;
    float defaultLimitW_ = kMissing;
};

} // namespace showme
