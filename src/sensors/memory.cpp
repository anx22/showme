#include "sensors/memory.h"
#include <winternl.h>
#include <psapi.h>
#include <cwchar>

namespace showme {

namespace {
// Anfang von SYSTEM_PERFORMANCE_INFORMATION (Klasse 2). Der Abruf kostet rund 13 µs,
// GetPerformanceInfo auf demselben Rechner über 600 µs, weil es zusätzlich alle Prozesse zählt.
struct SystemPerformance {
    LARGE_INTEGER idleTime, readTransfer, writeTransfer, otherTransfer;
    ULONG readOps, writeOps, otherOps;
    ULONG availablePages, committedPages, commitLimit, peakCommitment;
    ULONG pageFaults, copyOnWrite, transition, cacheTransition, demandZero;
    ULONG pageRead, pageReadIo, cacheRead, cacheIo;
    ULONG dirtyPagesWrite, dirtyWriteIo, mappedPagesWrite, mappedWriteIo;
};

// Name in der Form „\\??\\D:\\pagefile.sys“
struct Largest { SIZE_T pages; wchar_t drive; };
BOOL CALLBACK pageFile(void* context, ENUM_PAGE_FILE_INFORMATION* info, const wchar_t* name) {
    auto& best = *static_cast<Largest*>(context);
    const wchar_t* const colon = wcschr(name, L':');
    if (colon && colon > name && info->TotalSize > best.pages) best = {info->TotalSize, colon[-1]};
    return TRUE;
}
}

void MemorySensor::sample(Snapshot& s) {
    if (!pageFileKnown_) {
        Largest best{};
        K32EnumPageFilesW(pageFile, &best);
        s.mem.pageDrive = best.drive;
        pageFileKnown_ = true;
    }
    alignas(8) BYTE raw[1024];
    ULONG got = 0;
    MEMORYSTATUSEX ms{.dwLength = sizeof(ms)};
    const bool ok = GlobalMemoryStatusEx(&ms) &&
        NtQuerySystemInformation(static_cast<SYSTEM_INFORMATION_CLASS>(2), raw, sizeof(raw), &got) == 0 &&
        got >= sizeof(SystemPerformance);
    if (!ok) { s.mem.state = Avail::Failed; prevTime_ = 0; return; }

    const auto& p = *reinterpret_cast<const SystemPerformance*>(raw);
    constexpr double kGib = 1024.0 * 1024 * 1024, kPage = 4096;
    s.mem.totalGb = static_cast<double>(ms.ullTotalPhys) / kGib;
    s.mem.availableGb = static_cast<double>(ms.ullAvailPhys) / kGib;
    s.mem.commitGb = p.committedPages * kPage / kGib;
    s.mem.commitLimitGb = p.commitLimit * kPage / kGib;
    s.at(Metric::MemUsedGb) = static_cast<float>(s.mem.totalGb - s.mem.availableGb);
    s.at(Metric::MemUsed) = clampPercent(100.0 * (1.0 - s.mem.availableGb / s.mem.totalGb));
    s.at(Metric::MemCommit) = p.commitLimit ? clampPercent(100.0 * p.committedPages / p.commitLimit) : kMissing;

    const ULONGLONG t = now100ns();
    if (prevTime_ && t > prevTime_) {
        const double seconds = static_cast<double>(t - prevTime_) / 1e7;
        s.at(Metric::MemHardFaults) = static_cast<float>((p.pageRead - prevReads_) / seconds);
        s.at(Metric::MemPageOut) = static_cast<float>((p.dirtyPagesWrite - prevWrites_) / seconds);
    }
    prevReads_ = p.pageRead;
    prevWrites_ = p.dirtyPagesWrite;
    prevTime_ = t;
    s.mem.state = Avail::Ok;
}

} // namespace showme
