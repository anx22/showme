// Schlanker Zugriff auf Windows-Leistungsindikatoren über die PerfLib-V2-API.
// Gegenüber PDH entfallen rund 6 MB privater Speicher und jede Abhängigkeit von der Anzeigesprache.
#pragma once
#include <windows.h>
#include <perflib.h>

namespace showme {

class PerfQuery {
public:
    PerfQuery() = default;
    ~PerfQuery() { close(); }
    PerfQuery(const PerfQuery&) = delete;
    PerfQuery& operator=(const PerfQuery&) = delete;

    // instance "*" liefert alle Instanzen, counter PERF_WILDCARD_COUNTER alle Indikatoren.
    bool open(const GUID& set, ULONG counter, const wchar_t* instance, ULONG bufferBytes);
    bool add(const GUID& set, ULONG counter, const wchar_t* instance);
    bool read();
    void close();
    bool isOpen() const { return query_ != nullptr; }

    // Ruft visit(counterId, instanceName, rawValue) für jeden gelieferten Rohwert auf.
    template <class F> void each(F&& visit) const;

private:
    HANDLE query_ = nullptr;
    BYTE* buffer_ = nullptr;
    ULONG capacity_ = 0;
    ULONG filled_ = 0;
    ULONG single_ = 0;  // Kennung, wenn nur ein Indikator abgefragt wird

    static ULONGLONG raw(const PERF_COUNTER_DATA* d) {
        const BYTE* p = reinterpret_cast<const BYTE*>(d + 1);
        if (d->dwDataSize >= 8) { ULONGLONG v; memcpy(&v, p, 8); return v; }
        if (d->dwDataSize >= 4) { DWORD v; memcpy(&v, p, 4); return v; }
        return 0;
    }
    static const PERF_COUNTER_DATA* next(const PERF_COUNTER_DATA* d) {
        return reinterpret_cast<const PERF_COUNTER_DATA*>(reinterpret_cast<const BYTE*>(d) + d->dwSize);
    }
};

template <class F> void PerfQuery::each(F&& visit) const {
    if (filled_ < sizeof(PERF_DATA_HEADER)) return;
    const auto* head = reinterpret_cast<const PERF_DATA_HEADER*>(buffer_);
    const BYTE* p = reinterpret_cast<const BYTE*>(head + 1);
    const BYTE* const end = buffer_ + filled_;
    for (ULONG i = 0; i < head->dwNumCounters && p + sizeof(PERF_COUNTER_HEADER) <= end; ++i) {
        const auto* h = reinterpret_cast<const PERF_COUNTER_HEADER*>(p);
        const BYTE* body = reinterpret_cast<const BYTE*>(h + 1);
        // Aufbau je Abfrageart: [PERF_MULTI_COUNTERS] [PERF_MULTI_INSTANCES mit Instanzen] Daten.
        const bool counters = h->dwType == PERF_MULTIPLE_COUNTERS || h->dwType == PERF_COUNTERSET;
        const bool instances = h->dwType == PERF_MULTIPLE_INSTANCES || h->dwType == PERF_COUNTERSET;
        if (counters || instances) {
            const ULONG* ids = nullptr;
            ULONG idCount = 1;
            if (counters) {
                const auto* mc = reinterpret_cast<const PERF_MULTI_COUNTERS*>(body);
                ids = reinterpret_cast<const ULONG*>(mc + 1);
                idCount = mc->dwCounters;
                body += mc->dwSize;
            }
            auto values = [&](const wchar_t* name, const PERF_COUNTER_DATA* d) {
                for (ULONG c = 0; c < idCount; ++c, d = next(d)) visit(ids ? ids[c] : single_, name, raw(d));
                return reinterpret_cast<const BYTE*>(d);
            };
            if (instances) {
                const auto* mi = reinterpret_cast<const PERF_MULTI_INSTANCES*>(body);
                const BYTE* q = reinterpret_cast<const BYTE*>(mi + 1);
                for (ULONG n = 0; n < mi->dwInstances; ++n) {
                    const auto* ih = reinterpret_cast<const PERF_INSTANCE_HEADER*>(q);
                    q = values(reinterpret_cast<const wchar_t*>(ih + 1), reinterpret_cast<const PERF_COUNTER_DATA*>(q + ih->Size));
                }
            } else {
                values(L"", reinterpret_cast<const PERF_COUNTER_DATA*>(body));
            }
        }
        if (h->dwSize == 0) break;
        p += h->dwSize;
    }
}

namespace perfset {
inline constexpr GUID kProcessor{0xB4FC721A, 0x0378, 0x476F, {0x89, 0xBA, 0xA5, 0xA7, 0x9F, 0x81, 0x0B, 0x36}};
inline constexpr GUID kEnergy{0x06EBF20D, 0x17FB, 0x4338, {0xA0, 0x8D, 0x7A, 0x99, 0xF1, 0x7C, 0xA6, 0x78}};
inline constexpr GUID kGpuEngine{0x978C167D, 0x4764, 0x4D9C, {0x98, 0x24, 0x14, 0x74, 0x73, 0x51, 0xDC, 0x81}};
inline constexpr GUID kGpuProcessMemory{0xF802502B, 0x77B4, 0x4713, {0x81, 0xB3, 0x3B, 0xE0, 0x57, 0x59, 0xDA, 0x5D}};
}

} // namespace showme
