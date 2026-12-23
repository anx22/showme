#include "core/history.h"
#include <algorithm>

namespace showme {

History::History() {
    for (auto& row : data_) std::fill(std::begin(row), std::end(row), kMissing);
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

void History::forget(int metric) {
    std::fill(std::begin(data_[metric]), std::end(data_[metric]), kMissing);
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
