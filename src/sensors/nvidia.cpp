#include "sensors/nvidia.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

namespace showme {

uint32_t nvidiaThrottle(unsigned long long reasons) {
    const bool hot = reasons & (0x20 | 0x40), supply = reasons & 0x80;
    return (reasons & 0x04 ? ThrottlePower : 0u) | (hot ? ThrottleThermal : 0u) | (supply ? ThrottleSupply : 0u) |
           (reasons & 0x08 && !hot && !supply ? ThrottleUnclear : 0u);
}

struct Shared {
    volatile LONG sequence;     // ungerade, während geschrieben wird
    volatile LONG64 stampMs;    // GetTickCount64 der letzten vollständigen Messung
    volatile LONG paceMs;       // gewünschter Abstand, schreibt das Hauptprogramm
    NvidiaSample sample;
};

namespace {

constexpr wchar_t kSwitch[] = L"--nvidia-helper";

// Die benötigten NVML-Funktionen, selbst deklariert: kein NVIDIA-Header, keine Bindung beim Linken.
struct Nvml {
    using Device = void*;
    struct Utilization { unsigned gpu, memory; };
    int (*init)();
    int (*shutdown)();
    int (*byBus)(const char*, Device*);
    int (*utilization)(Device, Utilization*);
    int (*temperature)(Device, int, unsigned*);
    int (*threshold)(Device, int, unsigned*);
    int (*power)(Device, unsigned*);
    int (*limit)(Device, unsigned*);
    int (*defaultLimit)(Device, unsigned*);
    int (*clock)(Device, int, unsigned*);
    int (*maxClock)(Device, int, unsigned*);
    int (*pcie)(Device, int, unsigned*);
    int (*gen)(Device, unsigned*);
    int (*genMax)(Device, unsigned*);
    int (*width)(Device, unsigned*);
    int (*reasons)(Device, unsigned long long*);

    bool load() {
        const HMODULE m = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return false;
        auto get = [m](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)));
        };
        get(init, "nvmlInit_v2"); get(shutdown, "nvmlShutdown"); get(byBus, "nvmlDeviceGetHandleByPciBusId_v2");
        get(utilization, "nvmlDeviceGetUtilizationRates"); get(temperature, "nvmlDeviceGetTemperature");
        get(threshold, "nvmlDeviceGetTemperatureThreshold"); get(power, "nvmlDeviceGetPowerUsage");
        get(limit, "nvmlDeviceGetEnforcedPowerLimit"); get(defaultLimit, "nvmlDeviceGetPowerManagementDefaultLimit");
        get(clock, "nvmlDeviceGetClockInfo"); get(maxClock, "nvmlDeviceGetMaxClockInfo");
        get(pcie, "nvmlDeviceGetPcieThroughput"); get(gen, "nvmlDeviceGetCurrPcieLinkGeneration");
        get(genMax, "nvmlDeviceGetMaxPcieLinkGeneration"); get(width, "nvmlDeviceGetCurrPcieLinkWidth");
        get(reasons, "nvmlDeviceGetCurrentClocksThrottleReasons");
        return init && shutdown && byBus;
    }
};

void readOnce(const Nvml& n, Nvml::Device d, NvidiaSample& s) {
    unsigned v = 0;
    Nvml::Utilization u{};
    unsigned long long reasons = 0;
    s.valid &= NvidiaSample::kPowerLimit | NvidiaSample::kTempLimit | NvidiaSample::kMaxClock |
               NvidiaSample::kDefaultLimit | NvidiaSample::kLinkMax;
    if (n.utilization && !n.utilization(d, &u)) { s.memCtl = static_cast<float>(u.memory); s.valid |= NvidiaSample::kMemCtl; }
    if (n.temperature && !n.temperature(d, 0, &v)) { s.tempC = static_cast<float>(v); s.valid |= NvidiaSample::kTemp; }
    if (n.power && !n.power(d, &v)) { s.powerW = v / 1000.f; s.valid |= NvidiaSample::kPower; }
    if (n.clock && !n.clock(d, 0, &v)) { s.clockMhz = static_cast<float>(v); s.valid |= NvidiaSample::kClock; }
    unsigned gen = 0, width = 0;
    if (n.gen && n.width && !n.gen(d, &gen) && !n.width(d, &width)) { s.gen = gen; s.width = width; s.valid |= NvidiaSample::kLink; }
    if (n.reasons && !n.reasons(d, &reasons)) {
        s.throttle = nvidiaThrottle(reasons);
        s.valid |= NvidiaSample::kThrottle;
    }
    // NVML misst den PCIe-Durchsatz nur über je 20 ms. Mehrere Stichproben je Sekunde glätten das.
    double rx = 0, tx = 0;
    int good = 0;
    for (int i = 0; n.pcie && i < 4; ++i) {
        unsigned r = 0, t = 0;
        if (n.pcie(d, 1, &r) || n.pcie(d, 0, &t)) break;
        rx += r; tx += t; ++good;
    }
    if (good) {
        s.rxGBs = static_cast<float>(rx / good / 1e6);
        s.txGBs = static_cast<float>(tx / good / 1e6);
        s.valid |= NvidiaSample::kPcie;
    }
}

void readLimits(const Nvml& n, Nvml::Device d, NvidiaSample& s) {
    unsigned v = 0;
    if (n.limit && !n.limit(d, &v)) { s.powerLimitW = v / 1000.f; s.valid |= NvidiaSample::kPowerLimit; }
    if (n.defaultLimit && !n.defaultLimit(d, &v)) { s.defaultLimitW = v / 1000.f; s.valid |= NvidiaSample::kDefaultLimit; }
    if (n.maxClock && !n.maxClock(d, 0, &v)) { s.maxClockMhz = static_cast<float>(v); s.valid |= NvidiaSample::kMaxClock; }
    if (n.genMax && !n.genMax(d, &v)) { s.genMax = v; s.valid |= NvidiaSample::kLinkMax; }
    // Eingestelltes Temperaturziel; fehlt es, die Grenze, ab der die Karte den Takt senkt.
    if (n.threshold && ((!n.threshold(d, 5, &v) && v) || (!n.threshold(d, 3, &v) && v))) {
        s.tempLimitC = static_cast<float>(v);
        s.valid |= NvidiaSample::kTempLimit;
    }
}

HANDLE parseHandle(const wchar_t* t) { return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(wcstoull(t, nullptr, 16))); }

} // namespace

int nvidiaHelperMain(int argc, wchar_t** argv) {
    if (argc != 7 || wcscmp(argv[1], kSwitch) != 0) return -1;
    const Handle parent(parseHandle(argv[2])), stop(parseHandle(argv[3])), mapping(parseHandle(argv[4]));
    auto* shared = static_cast<Shared*>(MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(Shared)));
    Nvml nvml{};
    if (!shared || !nvml.load() || nvml.init()) return 2;
    char bus[32];
    sprintf_s(bus, "00000000:%02X:%02X.0", static_cast<unsigned>(wcstoul(argv[5], nullptr, 10)),
              static_cast<unsigned>(wcstoul(argv[6], nullptr, 10)));
    Nvml::Device device = nullptr;
    if (nvml.byBus(bus, &device)) { nvml.shutdown(); return 3; }

    const HANDLE waits[] = {stop.get(), parent.get()};
    NvidiaSample s;
    int failures = 0;
    for (unsigned round = 0;; ++round) {
        if (round % 30 == 0) readLimits(nvml, device, s);
        const ULONGLONG started = GetTickCount64();
        readOnce(nvml, device, s);
        failures = s.valid & (NvidiaSample::kTemp | NvidiaSample::kPower) ? 0 : failures + 1;
        if (failures >= 5) break;  // Gerät entfernt oder Treiber neu gestartet: Elternprozess startet neu
        InterlockedIncrement(&shared->sequence);
        shared->sample = s;
        InterlockedExchange64(&shared->stampMs, static_cast<LONG64>(GetTickCount64()));
        InterlockedIncrement(&shared->sequence);
        const ULONGLONG spent = GetTickCount64() - started;
        const ULONGLONG pace = static_cast<ULONGLONG>(std::clamp<LONG>(static_cast<LONG>(shared->paceMs), 1000, 5000));
        const DWORD pause = static_cast<DWORD>(pace - std::min<ULONGLONG>(spent, pace - 200));
        if (WaitForMultipleObjects(2, waits, FALSE, pause) != WAIT_TIMEOUT) break;
    }
    nvml.shutdown();
    return 0;
}

bool NvidiaHelper::start(uint32_t bus, uint32_t device) {
    if (running()) return true;
    stop();
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    mapping_ = Handle(CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof(Shared), nullptr));
    stop_ = Handle(CreateEventW(&inherit, TRUE, FALSE, nullptr));
    HANDLE self = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    const Handle parent(self);
    if (mapping_) shared_ = static_cast<Shared*>(MapViewOfFile(mapping_.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Shared)));
    if (!shared_ || !stop_ || !parent) { stop(); return false; }
    shared_->paceMs = paceMs_;

    wchar_t path[MAX_PATH], cmd[MAX_PATH + 160];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n == MAX_PATH) { stop(); return false; }
    auto hex = [](const Handle& h) { return static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(h.get())); };
    swprintf_s(cmd, L"\"%s\" %s %llx %llx %llx %u %u", path, kSwitch, hex(parent), hex(stop_), hex(mapping_), bus, device);

    // Nur die drei genannten Handles werden vererbt, sonst nichts.
    HANDLE list[] = {parent.get(), stop_.get(), mapping_.get()};
    alignas(16) BYTE attributes[128];
    SIZE_T size = sizeof(attributes);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes);
    PROCESS_INFORMATION pi{};
    bool ok = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size) != 0;
    // Normale Priorität: Mit niedrigerer verhungert der Prozess unter Volllast, also genau dann, wenn er gebraucht wird.
    if (ok) {
        ok = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, sizeof(list), nullptr, nullptr) &&
             CreateProcessW(path, cmd, nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                            nullptr, nullptr, &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    if (!ok) { stop(); return false; }
    CloseHandle(pi.hThread);
    process_ = Handle(pi.hProcess);
    return true;
}

void NvidiaHelper::pace(LONG ms) {
    paceMs_ = ms;
    if (shared_) shared_->paceMs = ms;
}

bool NvidiaHelper::running() { return process_ && WaitForSingleObject(process_.get(), 0) == WAIT_TIMEOUT; }

void NvidiaHelper::stop() {
    if (stop_) SetEvent(stop_.get());
    if (shared_) UnmapViewOfFile(shared_);
    shared_ = nullptr;
    process_.reset();
    stop_.reset();
    mapping_.reset();
}

bool NvidiaHelper::latest(NvidiaSample& out, ULONGLONG maxAgeMs) {
    if (!shared_) return false;
    for (int i = 0; i < 100; ++i) {
        const LONG before = ReadAcquire(&shared_->sequence);
        if (before == 0) return false;
        if (before & 1) { YieldProcessor(); continue; }
        out = shared_->sample;
        const LONG64 stamp = shared_->stampMs;
        MemoryBarrier();
        if (shared_->sequence == before) return GetTickCount64() - static_cast<ULONGLONG>(stamp) <= maxAgeMs;
    }
    return false;
}

} // namespace showme
