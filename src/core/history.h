// Ringpuffer über zehn Minuten mit festem Sekundenraster. Alle Messgrößen teilen eine Zeitachse.
// Der Speicher ist einmalig reserviert; nach dem Start wird nichts mehr angefordert.
#pragma once
#include "core/metrics.h"

namespace showme {

class History {
public:
    static constexpr int kSeconds = 600;

    History();

    // Trägt Werte für Sekunde `slot` ein. Umfasst die Messung mehrere Sekunden (`covers`),
    // gilt ihr Mittelwert für jede davon. Größere Abstände bleiben als Lücke (NaN) stehen.
    void push(int64_t slot, int covers, const float (&values)[kMetricCount]);

    // Wert vor `age` Sekunden, gemessen an der jüngsten Eintragung. NaN bei Lücke.
    float at(int metric, int age) const;
    float atSlot(int metric, int64_t slot) const;
    int64_t newest() const { return newest_; }

    // Verwirft den Verlauf einer Größe, etwa wenn ein Platz an ein anderes Gerät geht.
    void forget(int metric);

    struct Window { float mean = kMissing, min = kMissing, max = kMissing; int count = 0; };
    Window window(int metric, int seconds) const;

    // Auslastung je logischem Prozessor über die letzte Minute, ganze Prozent, 255 = Lücke.
    static constexpr int kCoreSeconds = 60;
    void pushCores(int64_t slot, int covers, const float* percent, int count);
    float core(int cpu, int age) const;

private:
    static int cell(int64_t slot) { return static_cast<int>(slot % kSeconds); }
    int64_t newest_ = -1;
    float data_[kMetricCount][kSeconds];
    int64_t coresNewest_ = -1;
    uint8_t cores_[kCoreSeconds][kMaxCpus];
};

} // namespace showme
