#include "sensors/cpu.h"
#include <winternl.h>
#include <algorithm>
#include <cwchar>

namespace showme {

namespace {
// Zählernummern des Indikatorensatzes "Processor Information"
constexpr ULONG kFrequency = 17, kPerformance = 24, kPerformanceBase = 25, kUtility = 26, kUtilityBase = 27,
                kLimit = 30, kLimitFlags = 31;
constexpr ULONG kEnergyTime = 1, kEnergyValue = 2;

using NtQueryEx = NTSTATUS(NTAPI*)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PVOID, ULONG, PULONG);
}

void CpuSensor::init(CpuInfo& info) {
    DWORD bytes = sizeof(info.name);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                 RRF_RT_REG_SZ, nullptr, info.name, &bytes);
    for (size_t n = wcslen(info.name); n && info.name[n - 1] == L' ';) info.name[--n] = 0;

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (auto* mem = static_cast<BYTE*>(HeapAlloc(GetProcessHeap(), 0, len))) {
        if (GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(mem), &len))
            for (DWORD o = 0; o < len; o += reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(mem + o)->Size)
                ++info.physical;
        HeapFree(GetProcessHeap(), 0, mem);
    }
    clock_.open(perfset::kProcessor, PERF_WILDCARD_COUNTER, L"_Total", 4096);
    energy_.open(perfset::kEnergy, PERF_WILDCARD_COUNTER, L"*", 4096);
}

void CpuSensor::rebase() {
    prevCount_ = 0;
    clockPrimed_ = false;
    energyTime_ = 0;
}

void CpuSensor::sample(Snapshot& s) {
    sampleLoad(s);
    sampleClock(s);
    samplePower(s);
}

void CpuSensor::sampleLoad(Snapshot& s) {
    static const auto query = reinterpret_cast<NtQueryEx>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformationEx")));
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION raw[64];
    Times now[kMaxCpus];
    int count = 0;
    // Jede Prozessorgruppe umfasst höchstens 64 logische Prozessoren.
    for (USHORT g = 0, groups = GetActiveProcessorGroupCount(); g < groups; ++g) {
        ULONG got = 0;
        if (!query || query(SystemProcessorPerformanceInformation, &g, sizeof(g), raw, sizeof(raw), &got) != 0) {
            s.cpu.load = Avail::Failed;
            prevCount_ = 0;
            return;
        }
        for (ULONG i = 0; i < got / sizeof(raw[0]) && count < kMaxCpus; ++i)  // KernelTime enthält IdleTime
            now[count++] = {static_cast<ULONGLONG>(raw[i].IdleTime.QuadPart),
                            static_cast<ULONGLONG>(raw[i].KernelTime.QuadPart + raw[i].UserTime.QuadPart)};
    }
    s.cpu.logical = count;
    if (prevCount_ == count) {
        ULONGLONG idle = 0, total = 0;
        float top = 0;
        for (int i = 0; i < count; ++i) {
            const ULONGLONG di = now[i].idle - prev_[i].idle, dt = now[i].total - prev_[i].total;
            const float load = dt ? clampPercent(100.0 - 100.0 * static_cast<double>(di) / static_cast<double>(dt)) : 0;
            s.cpu.core[i] = load;
            top = std::max(top, load);
            idle += di;
            total += dt;
        }
        if (total) {
            s.at(Metric::CpuTotal) = clampPercent(100.0 - 100.0 * static_cast<double>(idle) / static_cast<double>(total));
            s.at(Metric::CpuMaxCore) = top;
            s.cpu.load = Avail::Ok;
        }
    }
    std::copy_n(now, count, prev_);
    prevCount_ = count;
}

void CpuSensor::sampleClock(Snapshot& s) {
    if (!clock_.isOpen()) { s.cpu.clock = Avail::Unsupported; return; }
    if (!clock_.read()) {
        if (++clockFailures_ >= 3) s.cpu.clock = Avail::Failed;
        clockPrimed_ = false;
        return;
    }
    clockFailures_ = 0;
    ULONGLONG perf[2]{}, util[2]{}, base = 0, limit = 100, flags = 0;
    clock_.each([&](ULONG id, const wchar_t*, ULONGLONG v) {
        switch (id) {
            case kFrequency: base = v; break;
            case kPerformance: perf[0] = v; break;
            case kPerformanceBase: perf[1] = v; break;
            case kUtility: util[0] = v; break;
            case kUtilityBase: util[1] = v; break;
            case kLimit: limit = v; break;
            case kLimitFlags: flags = v; break;
        }
    });
    if (base) s.cpu.baseMhz = static_cast<float>(base);
    if (clockPrimed_ && base) {
        // Die Basiszähler sind 32 Bit breit und dürfen überlaufen.
        const DWORD dp = static_cast<DWORD>(perf[1]) - static_cast<DWORD>(perf_[1]);
        const DWORD du = static_cast<DWORD>(util[1]) - static_cast<DWORD>(util_[1]);
        if (dp) s.at(Metric::CpuClock) = static_cast<float>(static_cast<double>(perf[0] - perf_[0]) / dp * static_cast<double>(base) / 100.0);
        if (du) s.at(Metric::CpuEffective) = static_cast<float>(static_cast<double>(util[0] - util_[0]) / du * static_cast<double>(base) / 100.0);
        s.cpu.clock = Avail::Ok;
    }
    s.at(Metric::CpuLimit) = static_cast<float>(limit);
    s.cpu.limitFlags = static_cast<uint32_t>(flags);
    std::copy_n(perf, 2, perf_);
    std::copy_n(util, 2, util_);
    clockPrimed_ = true;
}

void CpuSensor::samplePower(Snapshot& s) {
    if (!energy_.isOpen()) { s.cpu.power = Avail::Unsupported; return; }
    if (!energy_.read()) {
        if (++energyFailures_ >= 3) s.cpu.power = Avail::Failed;
        energyTime_ = 0;
        return;
    }
    energyFailures_ = 0;
    ULONGLONG energy = 0, time = 0;
    energy_.each([&](ULONG id, const wchar_t* name, ULONGLONG v) {
        const size_t n = wcslen(name);
        if (wcsncmp(name, L"RAPL_", 5) != 0 || n < 4 || wcscmp(name + n - 4, L"_PKG") != 0) return;
        if (id == kEnergyValue) energy += v;
        else if (id == kEnergyTime) time = v;
    });
    if (!time) { s.cpu.power = Avail::Unsupported; return; }
    if (energyTime_ && time > energyTime_ && energy >= energyPrev_) {
        // Energie in Pikowattstunden, Zeit in Millisekunden: 1 pWh/ms = 3,6e-6 W.
        s.at(Metric::CpuPower) = static_cast<float>(static_cast<double>(energy - energyPrev_) / static_cast<double>(time - energyTime_) * 3.6e-6);
        s.cpu.power = Avail::Ok;
    }
    energyPrev_ = energy;
    energyTime_ = time;
}

} // namespace showme
