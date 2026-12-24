#include "core/history.h"
#include <algorithm>

namespace showme {

History::History() {
    for (auto& row : data_) std::fill(std::begin(row), std::end(row), kMissing);
    for (auto& row : cores_) std::fill(std::begin(row), std::end(row), uint8_t{255});
}

void History::pushCores(int64_t slot, int covers, const float* percent, int count) {
    if (slot < 0) return;
    // Alles seit der letzten Eintragung wird erst Lücke; nur die gemessenen Sekunden erhalten Werte.
    const int gap = coresNewest_ < 0 ? kCoreSeconds : static_cast<int>(std::clamp<int64_t>(slot - coresNewest_, 0, kCoreSeconds));
    for (int age = 0; age < gap; ++age)
        if (slot - age >= 0) std::fill_n(cores_[(slot - age) % kCoreSeconds], kMaxCpus, uint8_t{255});
    for (int age = 0; age < std::min(gap, std::max(covers, 1)) && slot - age >= 0; ++age)
        for (int i = 0; i < std::min(count, kMaxCpus); ++i) cores_[(slot - age) % kCoreSeconds][i] = static_cast<uint8_t>(std::clamp(percent[i], 0.f, 100.f) + 0.5f);
    coresNewest_ = slot;
}

float History::core(int cpu, int age) const {
    // Gezählt wird wie bei allen Werten ab der neuesten Messung, auch wenn die Kerne darin fehlen.
    const int64_t slot = newest_ - age;
    if (age < 0 || slot < 0 || slot > coresNewest_ || slot <= coresNewest_ - kCoreSeconds) return kMissing;
    const uint8_t v = cores_[slot % kCoreSeconds][cpu];
    return v == 255 ? kMissing : static_cast<float>(v);
}

void History::push(int64_t slot, int covers, const float (&values)[kMetricCount]) {
    if (slot < 0) return;
    if (newest_ >= 0 && slot < newest_) return; // Uhr lief rückwärts: Eintrag verwerfen
    if (newest_ >= 0) {
        // Übersprungene Sekunden werden Lücken, bevor die neue Messung sie teilweise füllt.
        const int64_t first = std::max(newest_ + 1, slot - kSeconds + 1);
        for (int64_t s = first; s <= slot; ++s)
            for (auto& row : data_) row[cell(s)] = kMissing;
    }
    const int64_t from = std::max<int64_t>({slot - std::clamp(covers, 1, kSeconds) + 1, newest_ + 1, 0});
    for (int64_t s = std::min(from, slot); s <= slot; ++s)
        for (int m = 0; m < kMetricCount; ++m) data_[m][cell(s)] = values[m];
    newest_ = slot;
}

float History::atSlot(int metric, int64_t slot) const {
    if (newest_ < 0 || slot < 0 || slot > newest_ || slot <= newest_ - kSeconds) return kMissing;
    return data_[metric][cell(slot)];
}

float History::at(int metric, int age) const { return atSlot(metric, newest_ - age); }

void History::follow(const Moves& m) {
    if (!m.any) return;
    auto shift = [&](const int* from, int count, int base, int metrics) {
        float old[kMaxDisks];
        for (int k = 0; k < metrics; ++k)
            for (int c = 0; c < kSeconds; ++c) {
                for (int i = 0; i < count; ++i) old[i] = data_[base + i * metrics + k][c];
                for (int i = 0; i < count; ++i) data_[base + i * metrics + k][c] = from[i] < 0 ? kMissing : old[from[i]];
            }
    };
    static_assert(kMaxNets <= kMaxDisks);
    shift(m.disk, kMaxDisks, kDiskBase, static_cast<int>(DiskMetric::Count));
    shift(m.net, kMaxNets, kNetBase, static_cast<int>(NetMetric::Count));
}

History::Window History::window(int metric, int seconds) const {
    Window w;
    double sum = 0;
    for (int age = 0; age < seconds; ++age) {
        const float v = at(metric, age);
        if (!has(v)) continue;
        sum += v;
        w.min = w.count ? std::min(w.min, v) : v;
        w.max = w.count ? std::max(w.max, v) : v;
        ++w.count;
    }
    if (w.count) w.mean = static_cast<float>(sum / w.count);
    return w;
}

} // namespace showme
