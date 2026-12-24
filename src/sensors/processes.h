// Verbraucher je Prozessname. Läuft nur bei geöffnetem Fenster oder wenn ein Befund einen Verursacher
// braucht: Ein Durchgang kostet bei 850 Prozessen rund 10 ms Rechenzeit.
#pragma once
#include "sensors/perflib.h"
#include "sensors/sensor.h"

namespace showme {

struct ProcessRow {
    wchar_t name[48]{};
    uint32_t pid = 0;      // Prozess mit dem größten Anteil
    int instances = 0;
    float cpu = 0;         // % der Gesamtkapazität
    float memGb = 0;       // privater Arbeitssatz
    float ioRead = 0, ioWrite = 0;  // MB/s, alle Dateizugriffe einschließlich Cache und Netzlaufwerke
    float hardFaults = 0;  // 1/s
    float gpu = kMissing;  // % der am stärksten belegten Engine
    float vramGb = kMissing, sharedGb = kMissing;
};

class ProcessScanner {
public:
    static constexpr int kMaxRows = 512;
    ~ProcessScanner() { release(); }

    // Der erste Durchgang nach release() liefert nur Bestände, ab dem zweiten auch Raten.
    // GPU-Werte zählen nur für die Karte `gpu`; ist sie leer, für alle.
    bool scan(const LUID& gpu);
    void release();

    const ProcessRow* rows() const { return arena_ ? arena_->rows : nullptr; }
    int count() const { return arena_ ? arena_->rowCount : 0; }
    bool hasRates() const { return arena_ && arena_->rates; }

    enum class By { Cpu, Memory, Io, Gpu, Vram, HardFaults };
    // Füllt `order` mit Zeilenindizes, absteigend nach Verbrauch.
    int top(By key, int* order, int max) const;

private:
    struct Prev { uint32_t pid; uint32_t faults; ULONGLONG created, cpu, read, write; };
    struct GpuPrev { ULONGLONG key, running; };
    struct Usage { uint32_t pid; float gpu; float vram, shared; };
    static constexpr int kMaxProcesses = 8192, kMaxEngines = 16384;
    struct Arena {
        ProcessRow rows[kMaxRows];
        Prev prev[2][kMaxProcesses];
        GpuPrev gpuPrev[2][kMaxEngines];
        Usage usage[kMaxProcesses];
        int rowCount, prevCount[2], gpuCount[2], usageCount, side;
        ULONGLONG time, gpuTime;
        bool rates, gpuValid;
    };
    void scanGpu(const LUID& gpu);
    Usage* usageFor(uint32_t pid, bool create);

    Arena* arena_ = nullptr;
    BYTE* buffer_ = nullptr;
    ULONG bufferBytes_ = 0;
    PerfQuery engines_, memory_;
};

} // namespace showme
