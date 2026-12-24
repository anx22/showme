// Was die Fenster zeigen: eine Kopie der Messdaten und die daraus abgeleiteten Größen und Sätze.
// Kennt keine Zeichenfläche, damit sich jede Aussage ohne Fenster prüfen lässt.
#pragma once
#include "analysis/diagnosis.h"
#include "core/format.h"
#include "sensors/processes.h"
#include "ui/icons.h"

namespace showme {

inline constexpr int kTopRows = 5;
inline constexpr int kTopKinds = 6;  // ProcessScanner::By

struct ViewData {
    Snapshot s;
    History h;
    Diagnosis d;
    Thresholds limits;
    ProcessRow top[kTopKinds][kTopRows];
    int topCount[kTopKinds]{};
    bool rates = false;    // Prozessraten liegen vor (ab dem zweiten Durchgang)
    bool paused = false;

    void copyProcesses(const ProcessScanner& p);
    const ProcessRow* largest(ProcessScanner::By by) const { const int i = static_cast<int>(by); return topCount[i] ? &top[i][0] : nullptr; }
};

// Welches Laufwerk und welcher Adapter gerade im Schaltbild stehen.
struct Focus { int disk = -1, net = -1; };
Focus followBusiest(const ViewData& v, Focus now);

class Reading {
public:
    Reading(const ViewData& data, Focus focus);

    float value(Metric m, int age = 0) const { return v.h.at(idx(m), age); }
    float disk(DiskMetric m, int age = 0) const { return f.disk < 0 ? kMissing : v.h.at(idx(f.disk, m), age); }
    float net(NetMetric m, int age = 0) const { return f.net < 0 ? kMissing : v.h.at(idx(f.net, m), age); }

    float load(Resource r, int age = 0) const;      // Prozentwert nach Spezifikation
    float gpu(int age = 0) const;                   // höchste Recheneinheit
    Metric gpuUnit() const;                         // stärkere von Compute und 3D
    float pcieToCard(int age) const;                // % der ausgehandelten Verbindung
    float pcieBack(int age) const;
    float diskRead(int age) const;                  // % des theoretischen oder bisher höchsten Durchsatzes
    float diskWrite(int age) const;
    float netDown(int age) const;                   // % der Leitung
    float netUp(int age) const;

private:
    float netShare(NetMetric m, int age) const;
    double netScale_[2]{};                          // Mbit/s je Richtung, für die ganze gezeigte Minute gleich
public:
    const DiskInfo* diskInfo() const { return f.disk < 0 ? nullptr : &v.s.disk[f.disk]; }
    const NetInfo* netInfo() const { return f.net < 0 ? nullptr : &v.s.net[f.net]; }

    const ViewData& v;
    const Focus f;
};

// Säule `back` Schritte vor der jüngsten: Höchstwert aus `step` Sekunden, auf feste Zeitgrenzen gelegt,
// damit eine Säule beim Weiterrücken ihren Inhalt behält. NaN, wenn in der Zeit nichts gemessen wurde.
template <class F> float columnMax(const History& h, int step, int back, F&& at) {
    const int64_t newest = h.newest();
    if (newest < 0) return kMissing;
    const int64_t bin = newest / step - back;
    float best = kMissing;
    for (int i = 0; i < step; ++i) {
        const int64_t age = newest - (bin * step + i);
        if (age < 0 || age >= History::kSeconds) continue;
        const float x = at(static_cast<int>(age));
        if (has(x) && (!has(best) || x > best)) best = x;
    }
    return best;
}

const wchar_t* resourceName(Resource r);
// Für Fehlerberichte: Geräte, Versionen, Zustand der Sensoren und Grenzwerte. Ohne Seriennummern, Namen des Rechners
// oder von Programmen; ein VPN steht dort nur als „VPN“. Liefert die Länge.
int systemDetails(wchar_t (&out)[4096], const Snapshot& s, const Thresholds& limits);
Text diskLabel(const DiskInfo& d);                  // „C:“ oder „Laufwerk 2“
Text plainName(const wchar_t* process);             // ohne „.exe“

// Die Diagnose in Worten: Titel und drei Zeilen, jede mit ihrem Icon.
struct Story {
    struct Line { Icon icon = Icon::Off; bool cause = false; Text text; };
    Text title;
    Line line[3];
    Text sentence;                                  // ein Satz für die Detail View
    Severity severity = Severity::None;
    Resource cause = Resource::Count, affected = Resource::Count;  // Count = keine
    int causeAge = -1;                              // Sekunden seit Beginn
};
Text headline(const Snapshot& s, const Finding& f);  // nur der Befund
Text headline(const Snapshot& s, const Diagnosis& d);
Story describe(const Reading& r);
Story welcome();                                    // Hinweis beim allerersten Start
Resource causeOf(Rule r);

} // namespace showme
