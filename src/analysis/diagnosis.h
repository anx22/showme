// Regelbasierte Diagnose. Kennt weder Sensoren noch Darstellung: liest Momentaufnahme und Verlauf,
// liefert Befunde mit Ursache, Folge und Beleggrad. Texte entstehen erst bei der Anzeige.
#pragma once
#include "core/history.h"
#include "core/metrics.h"

namespace showme {

struct Thresholds {
    float vramPercent = 95;
    float commitPercent = 92;
    float gpuHotC = 80;          // ab hier wird geprüft, ob die Karte wirklich drosselt
    float diskLatencySsdMs = 20;
    float diskLatencyHddMs = 100;
    float netPercent = 90;
    float internetDownMbit = 0;  // 0 = nicht angegeben, dann gilt die Linkgeschwindigkeit
    float internetUpMbit = 0;
};

enum class Rule : uint8_t {
    DiskFailing,      // SMART-Warnung des Laufwerks
    DiskHot,          // Laufwerk über seiner eigenen kritischen Temperatur
    MemoryExhausted,  // Commit-Limit fast erreicht
    GpuThermal,       // Takt wegen Temperatur gesenkt, vom Treiber bestätigt
    GpuHardware,      // Hardware-Schutzabschaltung bremst den Takt
    CpuLimited,       // Firmware begrenzt die Prozessorleistung
    VramFull,         // VRAM voll und Nachladen über PCIe
    MemoryPressure,   // RAM knapp und Auslagern
    DiskSlow,         // Laufwerk voll beschäftigt, aber kaum Durchsatz
    CpuSingleCore,    // ein Kern am Anschlag, GPU wartet
    NetErrors,        // Paketfehler oder Verwerfungen unter Last
    Count
};

enum class Severity : uint8_t { None, Warning, Critical };
enum class Evidence : uint8_t { Suspected, Likely, Confirmed };  // Vermutung, wahrscheinlich, belegt

struct Finding {
    Rule rule{};
    Severity severity = Severity::None;
    Evidence evidence = Evidence::Suspected;
    int64_t since = 0;           // Sekunde, in der der Zustand begann (nicht: erkannt wurde)
    int device = -1;             // Laufwerk oder Adapter
    float value = kMissing;      // Messwert der Ursache
    bool ramFull = false;        // nur MemoryPressure: belegter RAM ist der Auslöser, sonst die Speicherzusage
    float before = kMissing, after = kMissing;  // Folge: z. B. GPU-Last vorher und jetzt
};

enum class Load : uint8_t { Idle, Normal, Gpu, Cpu, Net, Disk };  // produktive Volllast ist kein Befund

struct Diagnosis {
    Finding finding;             // wichtigster aktiver Befund, severity None = keiner
    int active = 0;              // Anzahl aktiver Befunde
    Load load = Load::Normal;
    int64_t loadSince = 0;
    bool sensorLoss = false;
    bool wantsGpuProof = false;  // Drosselverdacht: NVML soll ihn belegen oder ausräumen
};

class Analyzer {
public:
    explicit Analyzer(const Thresholds& t) : limits_(t) {}
    void configure(const Thresholds& t) { limits_ = t; }
    const Diagnosis& update(const Snapshot& s, const History& h);
    const Diagnosis& current() const { return result_; }
    const Finding* active(Rule r) const { return state_[static_cast<int>(r)].on ? &state_[static_cast<int>(r)].finding : nullptr; }
    void reset();

private:
    struct State { bool on = false; int64_t trueSince = -1, falseSince = -1; Finding finding; };

    // Meldet erst, wenn `enter` durchgehend `enterSeconds` gilt, und nimmt erst zurück, wenn `stay`
    // durchgehend `leaveSeconds` nicht mehr gilt.
    void judge(Rule r, int64_t slot, bool enter, bool stay, int enterSeconds, int leaveSeconds, const Finding& f);
    void judgeLoad(const Snapshot& s, const History& h);

    Thresholds limits_;
    State state_[static_cast<int>(Rule::Count)];
    Load candidate_ = Load::Normal;
    int64_t candidateSince_ = -1;
    Diagnosis result_;
};

// Höchste Auslastung aller Rechen- und Videoeinheiten der GPU.
float gpuLoad(const Snapshot& s);
float gpuLoad(const History& h, int seconds);

} // namespace showme
