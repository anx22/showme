// Gemeinsames Vokabular aller Module: welche Messgrößen es gibt und in welchem Zustand sie sind.
#pragma once
#include <cmath>
#include <cstdint>
#include <limits>

namespace showme {

inline constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();
inline bool has(float v) { return !std::isnan(v); }

inline constexpr int kMaxDisks = 12;
inline constexpr int kMaxNets = 6;
inline constexpr int kMaxCpus = 256;

enum class Metric : uint16_t {
    CpuTotal,       // %
    CpuMaxCore,     // %
    CpuClock,       // MHz, nur während der Kern arbeitet
    CpuEffective,   // MHz, einschließlich Leerlaufzeit
    CpuPower,       // W, gesamtes Prozessorgehäuse
    CpuLimit,       // % Leistungsgrenze durch die Firmware (100 = keine)
    CpuTemp,        // °C, nur mit eingeschalteter Zusatzfunktion und offenem Fenster
    MemUsed,        // %
    MemUsedGb,      // GiB
    MemCommit,      // % des Commit-Limits
    MemHardFaults,  // Seiten/s vom Datenträger gelesen
    MemPageOut,     // Seiten/s auf Datenträger geschrieben
    Gpu3D,          // %
    GpuCompute,     // %
    GpuCopy,        // %
    GpuEncode,      // %
    GpuDecode,      // %
    GpuVram,        // %
    GpuVramGb,      // GiB
    GpuSharedGb,    // GiB Systemspeicher, den die GPU belegt
    GpuMemCtl,      // %
    GpuPcieRx,      // GB/s zur GPU
    GpuPcieTx,      // GB/s von der GPU
    GpuPcieLoad,    // % der stärkeren Richtung an der Verbindung, wie sie beim Messen ausgehandelt war
    GpuPower,       // W
    GpuTemp,        // °C
    GpuClock,       // MHz
    FixedCount
};

enum class DiskMetric : uint16_t { Read, Write, Active, Latency, Queue, Iops, Count }; // MB/s, MB/s, %, ms, -, 1/s
enum class NetMetric : uint16_t { Down, Up, Errors, Count };                            // Mbit/s, Mbit/s, Fehler und Verwerfungen je s

inline constexpr int kFixed = static_cast<int>(Metric::FixedCount);
inline constexpr int kDiskBase = kFixed;
inline constexpr int kNetBase = kDiskBase + kMaxDisks * static_cast<int>(DiskMetric::Count);
inline constexpr int kMetricCount = kNetBase + kMaxNets * static_cast<int>(NetMetric::Count);

constexpr int idx(Metric m) { return static_cast<int>(m); }
constexpr int idx(int disk, DiskMetric m) { return kDiskBase + disk * static_cast<int>(DiskMetric::Count) + static_cast<int>(m); }
constexpr int idx(int net, NetMetric m) { return kNetBase + net * static_cast<int>(NetMetric::Count) + static_cast<int>(m); }

// Warum ein Wert fehlt, ist Teil des Messwerts. Ein fehlender Sensor zeigt nie 0.
enum class Avail : uint8_t {
    Ok,
    Pending,      // noch kein zweiter Messpunkt oder Sensor startet gerade
    OnDemand,     // wird nur bei geöffnetem Fenster gemessen
    Failed,       // vorübergehend ausgefallen
    Off,          // Zusatzfunktion ist nicht eingeschaltet
    NoDriver,     // ohne Kernel-Treiber nicht messbar
    Unsupported,  // Gerät oder Treiber liefert den Wert nicht
};

struct CpuInfo {
    wchar_t name[64]{};
    int logical = 0;
    int physical = 0;
    float baseMhz = kMissing;
    float core[kMaxCpus]{};      // letzte Auslastung je logischem Prozessor in %
    uint32_t limitFlags = 0;
    Avail load = Avail::Pending, clock = Avail::Pending, power = Avail::Pending;
    Avail temperature = Avail::OnDemand;
};

struct MemInfo {
    double totalGb = 0, availableGb = 0, commitGb = 0, commitLimitGb = 0;
    Avail state = Avail::Pending;
    wchar_t pageDrive = 0;              // Laufwerk der größten Auslagerungsdatei, 0 = keine
};

enum GpuThrottle : uint32_t { ThrottlePower = 1, ThrottleThermal = 2, ThrottleSupply = 4, ThrottleUnclear = 8 };

struct GpuInfo {
    wchar_t name[64]{};
    double vramGb = 0;
    float powerLimitW = kMissing, tempLimitC = kMissing, maxClockMhz = kMissing;
    int pcieGen = 0, pcieGenMax = 0, pcieWidth = 0;
    float pcieTheoretical = kMissing;   // GB/s je Richtung auf der ausgehandelten Verbindung
    float pciePeak = kMissing;          // höchster gemessener Wert seit Start
    uint32_t throttle = 0;
    bool computeSeparate = false;       // weist der Treiber Compute getrennt von 3D aus?
    Avail engines = Avail::Pending, vendor = Avail::OnDemand;
};

struct DiskInfo {
    uint64_t id = 0;                    // bleibt gleich, auch wenn das Gerät an einen anderen Platz rückt
    int number = -1;
    wchar_t name[64]{};
    wchar_t letters[28]{};              // "C:", "D: E:"
    double sizeGb = 0, freeGb = -1;     // GiB wie im Explorer; freeGb < 0: kein Volume mit Buchstaben
    bool ssd = false, nvme = false, removable = false;
    float tempC = kMissing, tempWarnC = kMissing, tempCritC = kMissing;
    float wearPercent = kMissing, sparePercent = kMissing;
    uint8_t criticalWarning = 0;
    float theoreticalMBs = kMissing;    // aus der ausgehandelten PCIe-Verbindung
    float peakReadMBs = kMissing, peakWriteMBs = kMissing;
    Avail io = Avail::Pending, health = Avail::Pending;
};

struct NetInfo {
    uint64_t luid = 0;
    uint32_t index = 0;
    wchar_t name[64]{};                 // Verbindungsname, z. B. "Ethernet"
    wchar_t device[96]{};
    bool tunnel = false;                // VPN: läuft über einen physischen Adapter und zählt nicht mit
    bool wireless = false;
    double linkDown = 0, linkUp = 0;    // Mbit/s
    float peakDown = kMissing, peakUp = kMissing;
    uint64_t errors = 0, discards = 0;  // seit Start von Show Me
    float errorsPerSec = 0, discardsPerSec = 0;
    float packetsPerSec = kMissing;
    Avail state = Avail::Pending;
};

struct Snapshot {
    int64_t slot = 0;                   // Sekunde auf der gemeinsamen Zeitachse
    float value[kMetricCount];
    CpuInfo cpu;
    MemInfo mem;
    GpuInfo gpu;
    DiskInfo disk[kMaxDisks];
    NetInfo net[kMaxNets];
    int diskCount = 0, netCount = 0;

    Snapshot() { clear(); }
    void clear() { for (float& v : value) v = kMissing; }
    float& at(Metric m) { return value[idx(m)]; }
    float at(Metric m) const { return value[idx(m)]; }
    float at(int d, DiskMetric m) const { return value[idx(d, m)]; }
    float at(int n, NetMetric m) const { return value[idx(n, m)]; }
};

// Beim An- und Abstecken rücken Geräte auf andere Plätze. Sagt für jeden Platz in `now`, wo sein Gerät in `before` stand (-1: neu).
struct Moves {
    int disk[kMaxDisks], net[kMaxNets];
    bool any = false;
    Moves(const Snapshot& before, const Snapshot& now) {
        for (int i = 0; i < kMaxDisks; ++i) {
            disk[i] = -1;
            for (int k = 0; i < now.diskCount && k < before.diskCount; ++k) if (before.disk[k].id == now.disk[i].id) disk[i] = k;
            any |= disk[i] != (i < before.diskCount ? i : -1);
        }
        for (int i = 0; i < kMaxNets; ++i) {
            net[i] = -1;
            for (int k = 0; i < now.netCount && k < before.netCount; ++k) if (before.net[k].luid == now.net[i].luid) net[i] = k;
            any |= net[i] != (i < before.netCount ? i : -1);
        }
    }
    // Neuer Platz des Geräts, das vorher auf `old` stand, oder -1
    static int find(const int* from, int count, int old) { for (int i = 0; i < count; ++i) if (old >= 0 && from[i] == old) return i; return -1; }
    int diskNow(int old) const { return find(disk, kMaxDisks, old); }
    int netNow(int old) const { return find(net, kMaxNets, old); }
};

} // namespace showme
