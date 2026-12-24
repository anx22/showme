// Prüfwerkzeug: gibt alle Sensorwerte im Klartext aus und misst die Kosten eines Messdurchgangs.
//   showme_probe watch [Sekunden]    laufende Werte als CSV
//   showme_probe info                Geräte und Verfügbarkeit
//   showme_probe cost [Durchgänge]   Rechenzeit je Sensor
//   showme_probe top                 größte Verbraucher (nur Anzahl und Werte, Namen mit --names)
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <algorithm>
#include "sensors/sampler.h"

using namespace showme;

namespace {

const char* name(Avail a) {
    constexpr const char* n[] = {"ok", "wartet", "bei Bedarf", "ausgefallen", "ausgeschaltet", "ohne Kernel-Treiber nicht messbar", "nicht geliefert"};
    return n[static_cast<int>(a)];
}

struct Rig {
    Snapshot s;
    CpuSensor cpu; CpuTemperature temperature; MemorySensor mem; GpuSensor gpu; DiskSensor disk; NetworkSensor net;
    Rig(bool vendor) { cpu.init(s.cpu); net.init(); if (vendor) gpu.vendorStart(); }
    void sample(bool all) { s.clear(); cpu.sample(s); temperature.sample(s); mem.sample(s); gpu.sample(s, all); disk.sample(s); net.sample(s); cpu.samplePower(s); }
};

int info() {
    static Rig r(true);
    for (int i = 0; i < 4; ++i) { r.sample(true); Sleep(1000); }
    r.sample(true);
    r.disk.sampleHealth(r.s);
    DiskSensor::sampleFreeSpace(r.s);
    const Snapshot& s = r.s;
    printf("CPU  %ls, %d Kerne, %d Threads, Basis %.0f MHz\n", s.cpu.name, s.cpu.physical, s.cpu.logical, s.cpu.baseMhz);
    printf("     Last %s, Takt %s, Leistung %s, Temperatur %s (%.1f C)\n", name(s.cpu.load), name(s.cpu.clock), name(s.cpu.power), name(s.cpu.temperature), s.at(Metric::CpuTemp));
    printf("RAM  %.1f GiB, Commit %.1f von %.1f GiB\n", s.mem.totalGb, s.mem.commitGb, s.mem.commitLimitGb);
    printf("GPU  %ls, %.2f GiB nutzbar, Engines %s, NVML %s\n", s.gpu.name, s.gpu.vramGb, name(s.gpu.engines), name(s.gpu.vendor));
    printf("     Compute getrennt: %s, Limit %.0f W / %.0f C, PCIe %d.0 x%d (max %d.0), theoretisch %.1f GB/s\n", s.gpu.computeSeparate ? "ja" : "nein",
           s.gpu.powerLimitW, s.gpu.tempLimitC, s.gpu.pcieGen, s.gpu.pcieWidth, s.gpu.pcieGenMax, s.gpu.pcieTheoretical);
    for (int i = 0; i < s.diskCount; ++i) {
        const DiskInfo& d = s.disk[i];
        printf("DISK %d %ls [%ls] %.0f GB frei %.0f, %s%s, E/A %s, Zustand %s, %.0f C (warn %.0f, krit %.0f), Verschleiss %.0f %%, Reserve %.0f %%, PCIe %.0f MB/s\n", d.number, d.name,
               d.letters, d.sizeGb, d.freeGb, d.nvme ? "NVMe" : d.ssd ? "SSD" : "HDD", d.removable ? " extern" : "", name(d.io), name(d.health), d.tempC, d.tempWarnC, d.tempCritC,
               d.wearPercent, d.sparePercent, d.theoreticalMBs);
    }
    for (int i = 0; i < s.netCount; ++i)
        printf("NET  %d %s%s, Link %.0f/%.0f Mbit/s, %s\n", i, s.net[i].tunnel ? "Tunnel" : "physisch", s.net[i].wireless ? " WLAN" : "", s.net[i].linkDown, s.net[i].linkUp, name(s.net[i].state));
    return 0;
}

int watch(int seconds) {
    static Rig r(true);
    printf("t;cpu;kern;mhz;effektiv;cpu_w;cpu_c;ram;commit;faults;3d;compute;copy;enc;dec;vram_gib;shared_gib;memctl;rx;tx;gpu_w;gpu_c;gpu_mhz;drossel");
    r.sample(true);
    for (int i = 0; i < r.s.diskCount; ++i) printf(";d%d_r;d%d_w;d%d_akt;d%d_ms", r.s.disk[i].number, r.s.disk[i].number, r.s.disk[i].number, r.s.disk[i].number);
    for (int i = 0; i < r.s.netCount; ++i) printf(";n%d_down;n%d_up", i, i);
    printf("\n");
    for (int t = 1; t <= seconds; ++t) {
        Sleep(1000 - GetTickCount64() % 1000);
        r.sample(true);
        SYSTEMTIME st; GetLocalTime(&st);
        printf("%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
        constexpr Metric cols[] = {Metric::CpuTotal, Metric::CpuMaxCore, Metric::CpuClock, Metric::CpuEffective, Metric::CpuPower, Metric::CpuTemp, Metric::MemUsed, Metric::MemCommit,
            Metric::MemHardFaults, Metric::Gpu3D, Metric::GpuCompute, Metric::GpuCopy, Metric::GpuEncode, Metric::GpuDecode, Metric::GpuVramGb, Metric::GpuSharedGb,
            Metric::GpuMemCtl, Metric::GpuPcieRx, Metric::GpuPcieTx, Metric::GpuPower, Metric::GpuTemp, Metric::GpuClock};
        for (Metric m : cols) has(r.s.at(m)) ? printf(";%.2f", r.s.at(m)) : printf(";-");
        printf(";%u", r.s.gpu.throttle);
        for (int i = 0; i < r.s.diskCount; ++i)
            printf(";%.1f;%.1f;%.1f;%.2f", r.s.at(i, DiskMetric::Read), r.s.at(i, DiskMetric::Write), r.s.at(i, DiskMetric::Active), r.s.at(i, DiskMetric::Latency));
        for (int i = 0; i < r.s.netCount; ++i) printf(";%.2f;%.2f", r.s.at(i, NetMetric::Down), r.s.at(i, NetMetric::Up));
        printf("\n");
        fflush(stdout);
    }
    return 0;
}

template <class F> void cost(const char* label, int rounds, F&& f) {
    static double us[4096], wall[4096];
    rounds = std::min(rounds, 4096);
    LARGE_INTEGER freq; QueryPerformanceFrequency(&freq);
    HKEY k{}; DWORD mhz = 3000, n = sizeof(mhz);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", RRF_RT_REG_DWORD, nullptr, &mhz, &n);
    (void)k;
    f();
    for (int i = 0; i < rounds; ++i) {
        Sleep(100);
        ULONG64 a, b; LARGE_INTEGER x, y;
        QueryPerformanceCounter(&x); QueryThreadCycleTime(GetCurrentThread(), &a);
        f();
        QueryThreadCycleTime(GetCurrentThread(), &b); QueryPerformanceCounter(&y);
        us[i] = static_cast<double>(b - a) / mhz;
        wall[i] = static_cast<double>(y.QuadPart - x.QuadPart) * 1e6 / static_cast<double>(freq.QuadPart);
    }
    std::sort(us, us + rounds); std::sort(wall, wall + rounds);
    printf("%-22s CPU-Zeit median %8.0f us  p95 %8.0f   Dauer median %8.0f us  p95 %8.0f\n", label, us[rounds / 2], us[rounds * 95 / 100], wall[rounds / 2], wall[rounds * 95 / 100]);
    fflush(stdout);
}

int costs(int rounds) {
    static Rig r(false);
    Snapshot& s = r.s;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);  // wie der Messthread des Programms
    cost("CPU", rounds, [&] { r.cpu.sample(s); });
    cost("CPU-Leistung", rounds, [&] { r.cpu.samplePower(s); });
    cost("RAM", rounds, [&] { r.mem.sample(s); });
    cost("GPU (Tray)", rounds, [&] { r.gpu.sample(s, false); });
    cost("GPU (alle Engines)", rounds, [&] { r.gpu.sample(s, true); });
    cost("Laufwerke", rounds, [&] { r.disk.sample(s); });
    cost("Netz", rounds, [&] { r.net.sample(s); });
    cost("Durchgang (Tray)", rounds, [&] { r.sample(false); });
    static ProcessScanner p;
    cost("Prozesse mit GPU", std::min(rounds, 20), [&] { p.scan(true); });
    return 0;
}

int top(bool names) {
    static ProcessScanner p;
    if (!p.scan(true)) { printf("Abfrage fehlgeschlagen\n"); return 1; }
    Sleep(2000);
    p.scan(true);
    using By = ProcessScanner::By;
    constexpr struct { By by; const char* n; } kinds[] = {{By::Cpu, "CPU"}, {By::Memory, "RAM"}, {By::Io, "E/A"}, {By::Gpu, "GPU"}, {By::Vram, "VRAM"}};
    printf("%d Namen\n", p.count());
    for (const auto& k : kinds) {
        int order[5];
        const int n = p.top(k.by, order, 5);
        printf("%s\n", k.n);
        for (int i = 0; i < n; ++i) {
            const ProcessRow& r = p.rows()[order[i]];
            printf("  %-32ls x%-3d cpu %.1f %%  ram %.2f GiB  io %.1f/%.1f MB/s  gpu %.1f %%  vram %.2f GiB  geteilt %.2f GiB\n", names ? r.name : L"(Prozess)", r.instances, r.cpu,
                   r.memGb, r.ioRead, r.ioWrite, r.gpu, r.vramGb, r.sharedGb);
        }
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (const int r = nvidiaHelperMain(argc, argv); r >= 0) return r;
    const wchar_t* cmd = argc > 1 ? argv[1] : L"info";
    const int n = argc > 2 ? _wtoi(argv[2]) : 0;
    if (!wcscmp(cmd, L"watch")) return watch(n > 0 ? n : 10);
    if (!wcscmp(cmd, L"cost")) return costs(n > 0 ? n : 60);
    if (!wcscmp(cmd, L"top")) return top(argc > 2 && !wcscmp(argv[2], L"--names"));
    return info();
}
