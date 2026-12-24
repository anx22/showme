#include "sensors/processes.h"
#include <winternl.h>
#include <algorithm>
#include <cwchar>

namespace showme {

namespace {

struct ProcessRecord {  // SYSTEM_PROCESS_INFORMATION; winternl.h verdeckt die benötigten Felder
    ULONG next, threads;
    LARGE_INTEGER privateWorkingSet;
    ULONG hardFaults, threadsPeak;
    ULONGLONG cycles;
    LARGE_INTEGER created, user, kernel;
    UNICODE_STRING image;
    LONG basePriority;
    HANDLE pid, parent;
    ULONG handles, session;
    ULONG_PTR uniqueKey;
    SIZE_T peakVirtual, virtualSize;
    ULONG pageFaults;
    SIZE_T peakWorkingSet, workingSet, quota[4], pagefile, peakPagefile, privatePages;
    LARGE_INTEGER readOps, writeOps, otherOps, readBytes, writeBytes, otherBytes;
};
static_assert(sizeof(ProcessRecord) == 256);

template <class T, class Key> const T* lookup(const T* data, int n, ULONGLONG key, Key of) {
    const T* end = data + n;
    const T* it = std::lower_bound(data, end, key, [&](const T& a, ULONGLONG k) { return of(a) < k; });
    return it != end && of(*it) == key ? it : nullptr;
}

} // namespace

void ProcessScanner::release() {
    engines_.close();
    memory_.close();
    if (arena_) VirtualFree(arena_, 0, MEM_RELEASE);
    if (buffer_) VirtualFree(buffer_, 0, MEM_RELEASE);
    arena_ = nullptr;
    buffer_ = nullptr;
    bufferBytes_ = 0;
}

bool ProcessScanner::scan(const LUID& gpu) {
    if (!arena_) arena_ = static_cast<Arena*>(VirtualAlloc(nullptr, sizeof(Arena), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!arena_) return false;
    for (int attempt = 0;; ++attempt) {
        ULONG need = 0;
        const NTSTATUS st = buffer_ ? NtQuerySystemInformation(SystemProcessInformation, buffer_, bufferBytes_, &need) : -1;
        if (st == 0) break;
        if (attempt == 4) return false;
        const ULONG want = std::max(need + need / 4, bufferBytes_ ? bufferBytes_ * 2 : 1u << 20);
        if (buffer_) VirtualFree(buffer_, 0, MEM_RELEASE);
        buffer_ = static_cast<BYTE*>(VirtualAlloc(nullptr, want, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        bufferBytes_ = buffer_ ? want : 0;
        if (!buffer_) return false;
    }
    scanGpu(gpu);

    Arena& a = *arena_;
    const ULONGLONG t = now100ns();
    const double span = a.time ? static_cast<double>(t - a.time) : 0;
    const double cpus = std::max<DWORD>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    const int old = a.side, cur = 1 - a.side;
    int seen = 0;
    a.rowCount = 0;
    constexpr double kGib = 1024.0 * 1024 * 1024;
    float best[kMaxRows]{};

    for (const BYTE* p = buffer_;;) {
        const auto& r = *reinterpret_cast<const ProcessRecord*>(p);
        const uint32_t pid = static_cast<uint32_t>(reinterpret_cast<ULONG_PTR>(r.pid));
        if (pid != 0) {  // 0 ist der Leerlaufprozess
            const Prev now{pid, r.hardFaults, static_cast<ULONGLONG>(r.created.QuadPart),
                           static_cast<ULONGLONG>(r.user.QuadPart + r.kernel.QuadPart),
                           static_cast<ULONGLONG>(r.readBytes.QuadPart), static_cast<ULONGLONG>(r.writeBytes.QuadPart)};
            if (seen < kMaxProcesses) a.prev[cur][seen++] = now;

            wchar_t name[48];
            const size_t n = std::min<size_t>(r.image.Length / sizeof(wchar_t), std::size(name) - 1);
            if (n) wmemcpy(name, r.image.Buffer, n);
            name[n] = 0;
            if (!n) wcscpy_s(name, L"System");

            int row = 0;
            while (row < a.rowCount && _wcsicmp(a.rows[row].name, name) != 0) ++row;
            if (row == a.rowCount && a.rowCount < kMaxRows) {
                a.rows[a.rowCount++] = {};
                wcscpy_s(a.rows[row].name, name);
            }
            if (row < a.rowCount) {
                ProcessRow& out = a.rows[row];
                ++out.instances;
                const float mem = static_cast<float>(static_cast<double>(r.privateWorkingSet.QuadPart) / kGib);
                out.memGb += mem;
                float share = mem / 1024;
                const Prev* before = lookup(a.prev[old], a.prevCount[old], pid, [](const Prev& v) { return ULONGLONG{v.pid}; });
                if (span > 0 && before && before->created == now.created) {
                    const double seconds = span / 1e7;
                    const float cpu = static_cast<float>(100.0 * static_cast<double>(now.cpu - before->cpu) / span / cpus);
                    out.cpu += cpu;
                    out.ioRead += static_cast<float>(static_cast<double>(now.read - before->read) / 1e6 / seconds);
                    out.ioWrite += static_cast<float>(static_cast<double>(now.write - before->write) / 1e6 / seconds);
                    out.hardFaults += static_cast<float>((now.faults - before->faults) / seconds);
                    share += cpu;
                }
                if (const Usage* u = a.gpuValid ? usageFor(pid, false) : nullptr) {
                    if (has(u->gpu)) { out.gpu = (has(out.gpu) ? out.gpu : 0) + u->gpu; share += u->gpu; }
                    out.vramGb = (has(out.vramGb) ? out.vramGb : 0) + u->vram;
                    out.sharedGb = (has(out.sharedGb) ? out.sharedGb : 0) + u->shared;
                    share += u->vram;
                }
                if (share >= best[row]) { best[row] = share; out.pid = pid; }
            }
        }
        if (!r.next) break;
        p += r.next;
    }
    std::sort(a.prev[cur], a.prev[cur] + seen, [](const Prev& x, const Prev& y) { return x.pid < y.pid; });
    a.prevCount[cur] = seen;
    a.side = cur;
    a.rates = span > 0;
    a.time = t;
    return true;
}

ProcessScanner::Usage* ProcessScanner::usageFor(uint32_t pid, bool create) {
    Arena& a = *arena_;
    for (int i = 0; i < a.usageCount; ++i)
        if (a.usage[i].pid == pid) return &a.usage[i];
    if (!create || a.usageCount == kMaxProcesses) return nullptr;
    a.usage[a.usageCount] = {pid, kMissing, 0, 0};
    return &a.usage[a.usageCount++];
}

void ProcessScanner::scanGpu(const LUID& gpu) {
    Arena& a = *arena_;
    a.usageCount = 0;
    a.gpuValid = false;
    if (!engines_.isOpen()) engines_.open(perfset::kGpuEngine, 1, L"*", 256 << 10);
    if (!memory_.isOpen()) memory_.open(perfset::kGpuProcessMemory, PERF_WILDCARD_COUNTER, L"*", 128 << 10);
    if (!engines_.read() || !memory_.read()) return;

    auto other = [&](unsigned hi, unsigned lo) { return (gpu.LowPart || gpu.HighPart) && (hi != static_cast<unsigned>(gpu.HighPart) || lo != gpu.LowPart); };
    const int old = a.side, cur = 1 - a.side;
    const ULONGLONG t = now100ns();
    const double span = a.gpuTime ? static_cast<double>(t - a.gpuTime) : 0;
    int n = 0;
    engines_.each([&](ULONG, const wchar_t* name, ULONGLONG running) {
        // pid_1234_luid_0x00000000_0x00014DAD_phys_0_eng_3_engtype_Copy
        unsigned pid = 0, hi = 0, lo = 0, phys = 0, eng = 0;
        if (swscanf_s(name, L"pid_%u_luid_0x%x_0x%x_phys_%u_eng_%u", &pid, &hi, &lo, &phys, &eng) != 5 || n == kMaxEngines || other(hi, lo)) return;
        const ULONGLONG key = static_cast<ULONGLONG>(pid) << 32 | (static_cast<ULONGLONG>(lo) & 0xFFFFFF) << 8 | (phys & 3) << 6 | (eng & 63);
        a.gpuPrev[cur][n++] = {key, running};
        const GpuPrev* before = lookup(a.gpuPrev[old], a.gpuCount[old], key, [](const GpuPrev& v) { return v.key; });
        if (span <= 0 || !before || running < before->running) return;
        const float load = clampPercent(100.0 * static_cast<double>(running - before->running) / span);
        if (Usage* u = usageFor(pid, load > 0)) u->gpu = std::max(has(u->gpu) ? u->gpu : 0.f, load);
    });
    std::sort(a.gpuPrev[cur], a.gpuPrev[cur] + n, [](const GpuPrev& x, const GpuPrev& y) { return x.key < y.key; });
    a.gpuCount[cur] = n;
    a.gpuTime = t;

    constexpr double kGib = 1024.0 * 1024 * 1024;
    memory_.each([&](ULONG id, const wchar_t* name, ULONGLONG v) {
        unsigned pid = 0, hi = 0, lo = 0;
        if ((id != 4 && id != 5) || !v || swscanf_s(name, L"pid_%u_luid_0x%x_0x%x", &pid, &hi, &lo) != 3 || other(hi, lo)) return;
        if (Usage* u = usageFor(pid, true)) (id == 4 ? u->vram : u->shared) += static_cast<float>(static_cast<double>(v) / kGib);
    });
    a.gpuValid = true;
}

int ProcessScanner::top(By key, int* order, int max) const {
    auto value = [&](int i) {
        const ProcessRow& r = arena_->rows[i];
        switch (key) {
            case By::Cpu: return r.cpu;
            case By::Memory: return r.memGb;
            case By::Io: return r.ioRead + r.ioWrite;
            case By::Gpu: return has(r.gpu) ? r.gpu : 0.f;
            case By::Vram: return has(r.vramGb) ? r.vramGb : 0.f;
            case By::HardFaults: return r.hardFaults;
        }
        return 0.f;
    };
    int n = 0;
    for (int i = 0; i < count(); ++i) {
        const float v = value(i);
        if (v <= 0 || (n == max && v <= value(order[n - 1]))) continue;
        int at = n < max ? n++ : max - 1;
        for (; at > 0 && value(order[at - 1]) < v; --at) order[at] = order[at - 1];
        order[at] = i;
    }
    return n;
}

} // namespace showme
