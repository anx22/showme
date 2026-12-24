#include "ui/model.h"
#include <algorithm>
#include <cwchar>

namespace showme {

using By = ProcessScanner::By;

void ViewData::copyProcesses(const ProcessScanner& p) {
    rates = p.hasRates();
    for (int k = 0; k < kTopKinds; ++k) {
        int order[kTopRows];
        topCount[k] = p.top(static_cast<By>(k), order, kTopRows);
        for (int i = 0; i < topCount[k]; ++i) top[k][i] = p.rows()[order[i]];
    }
}

Focus followBusiest(const ViewData& v, Focus now) {
    auto disk = [&](int d) { const float m = v.h.window(idx(d, DiskMetric::Active), 10).mean; return has(m) ? m : 0.f; };
    if (now.disk >= v.s.diskCount) now.disk = -1;
    if (now.disk < 0) {
        // Start mit dem Systemlaufwerk, sonst springt die Anzeige im Leerlauf zwischen den Laufwerken.
        wchar_t windows[MAX_PATH]{};
        GetWindowsDirectoryW(windows, MAX_PATH);
        const wchar_t letter[] = {windows[0], L':', 0};
        for (int d = 0; d < v.s.diskCount && now.disk < 0; ++d) if (wcsstr(v.s.disk[d].letters, letter)) now.disk = d;
        if (now.disk < 0 && v.s.diskCount) now.disk = 0;
    }
    for (int d = 0; d < v.s.diskCount; ++d) if (disk(d) > disk(now.disk) + 10) now.disk = d;

    auto net = [&](int n) {
        const float a = v.h.window(idx(n, NetMetric::Down), 10).mean, b = v.h.window(idx(n, NetMetric::Up), 10).mean;
        return v.s.net[n].tunnel ? -1.f : (has(a) ? a : 0) + (has(b) ? b : 0);
    };
    if (now.net >= v.s.netCount || (now.net >= 0 && v.s.net[now.net].tunnel)) now.net = -1;
    for (int n = 0; n < v.s.netCount; ++n)
        if (!v.s.net[n].tunnel && (now.net < 0 || net(n) > net(now.net) * 1.5f + 1)) now.net = n;
    return now;
}

// ---- Abgeleitete Größen ----------------------------------------------------------------------

namespace {
float larger(float a, float b) { return !has(a) ? b : !has(b) ? a : std::max(a, b); }
float share(float v, double capacity) { return has(v) && capacity > 0 ? static_cast<float>(std::clamp(100.0 * v / capacity, 0.0, 100.0)) : kMissing; }
}

float Reading::gpu(int age) const {
    return larger(larger(value(Metric::Gpu3D, age), value(Metric::GpuCompute, age)), larger(value(Metric::GpuEncode, age), value(Metric::GpuDecode, age)));
}

Metric Reading::gpuUnit() const {
    const float a = v.h.window(idx(Metric::GpuCompute), 10).mean, b = v.h.window(idx(Metric::Gpu3D), 10).mean;
    return has(a) && (!has(b) || a > b) ? Metric::GpuCompute : Metric::Gpu3D;
}

float Reading::load(Resource r, int age) const {
    switch (r) {
        case Resource::Cpu: return value(Metric::CpuTotal, age);
        case Resource::Gpu: return gpu(age);
        case Resource::Vram: return value(Metric::GpuVram, age);
        case Resource::Ram: return value(Metric::MemUsed, age);
        case Resource::Pcie: return value(Metric::GpuPcieLoad, age);
        case Resource::Disk: return disk(DiskMetric::Active, age);
        case Resource::Net: return larger(netDown(age), netUp(age));
        default: return kMissing;
    }
}

float Reading::pcieToCard(int age) const {
    const float a = value(Metric::GpuPcieRx, age), b = value(Metric::GpuPcieTx, age), load = value(Metric::GpuPcieLoad, age);
    return !has(a) || !has(b) || !has(load) ? kMissing : std::max(a, b) > 0 ? load * a / std::max(a, b) : 0;
}
float Reading::pcieBack(int age) const {
    const float a = value(Metric::GpuPcieRx, age), b = value(Metric::GpuPcieTx, age), load = value(Metric::GpuPcieLoad, age);
    return !has(a) || !has(b) || !has(load) ? kMissing : std::max(a, b) > 0 ? load * b / std::max(a, b) : 0;
}

float Reading::diskRead(int age) const {
    const DiskInfo* d = diskInfo();
    return d ? share(disk(DiskMetric::Read, age), has(d->theoreticalMBs) ? d->theoreticalMBs : larger(d->peakReadMBs, d->peakWriteMBs)) : kMissing;
}
float Reading::diskWrite(int age) const {
    const DiskInfo* d = diskInfo();
    return d ? share(disk(DiskMetric::Write, age), has(d->theoreticalMBs) ? d->theoreticalMBs : larger(d->peakReadMBs, d->peakWriteMBs)) : kMissing;
}

double Reading::netCapacity(bool down) const {
    const NetInfo* n = netInfo();
    if (!n) return 0;
    const float own = down ? v.limits.internetDownMbit : v.limits.internetUpMbit;
    return own > 0 ? own : down ? n->linkDown : n->linkUp;
}
float Reading::netDown(int age) const { return share(net(NetMetric::Down, age), netCapacity(true)); }
float Reading::netUp(int age) const { return share(net(NetMetric::Up, age), netCapacity(false)); }

// ---- Texte -----------------------------------------------------------------------------------

const wchar_t* resourceName(Resource r) {
    const wchar_t* const n[] = {L"CPU", L"GPU", L"VRAM", L"RAM", L"PCIe", tr(L"Laufwerk", L"Drive"), tr(L"Netz", L"Network"), L""};
    return n[static_cast<int>(r)];
}

Text diskLabel(const DiskInfo& d) {
    Text t;
    if (d.letters[0]) return t.add(d.letters);
    return t.number(d.number, 0);
}

Text plainName(const wchar_t* process) {
    Text t;
    t.add(process);
    const size_t n = t.size();
    if (n > 4 && _wcsicmp(t.s + n - 4, L".exe") == 0) t.s[n - 4] = 0;
    return t;
}

Resource causeOf(Rule r) {
    switch (r) {
        case Rule::DiskFailing: case Rule::DiskHot: case Rule::DiskSlow: return Resource::Disk;
        case Rule::MemoryExhausted: case Rule::MemoryPressure: return Resource::Ram;
        case Rule::GpuThermal: case Rule::GpuHardware: return Resource::Gpu;
        case Rule::CpuLimited: case Rule::CpuSingleCore: return Resource::Cpu;
        case Rule::VramFull: return Resource::Vram;
        case Rule::NetErrors: return Resource::Net;
        default: return Resource::Count;
    }
}

namespace {

constexpr wchar_t kNb[] = L"\u00a0";  // geschütztes Leerzeichen vor Einheiten

Text drive(const Snapshot& s, int device) {
    Text t;
    t.add(tr(L"Laufwerk ", L"Drive "));
    if (device >= 0 && device < s.diskCount) t.add(diskLabel(s.disk[device]).c_str());
    return t;
}

Text& percent(Text& t, float v) { return t.percent(v).add(percentSign()); }

// „VRAM seit 22 s bei 98 %“, englisch „VRAM at 98% for 22 s“
Text& sustained(Text& t, const wchar_t* what, float v, const Text& age) {
    t.add(what);
    return english ? percent(t.add(L" at "), v).add(L" for ").add(age.c_str()) : percent(t.add(tr(L" seit ", L" for ")).add(age.c_str()).add(tr(L" bei ", L" at ")), v);
}

} // namespace

Text headline(const Snapshot& s, const Diagnosis& d) {
    Text t;
    const Finding& f = d.finding;
    if (f.severity != Severity::None) {
        switch (f.rule) {
            case Rule::DiskFailing: return drive(s, f.device).add(tr(L" meldet einen Defekt", L" reports a fault"));
            case Rule::DiskHot: return drive(s, f.device).add(tr(L" ist zu heiß", L" is too hot"));
            case Rule::MemoryExhausted: return t.add(tr(L"Speicher fast erschöpft", L"Memory almost exhausted"));
            case Rule::GpuThermal: return t.add(tr(L"GPU zu heiß, der Takt sinkt", L"GPU too hot, clock is dropping"));
            case Rule::GpuHardware: return t.add(tr(L"Hardware-Schutz senkt den GPU-Takt", L"Hardware protection lowers the GPU clock"));
            case Rule::CpuLimited: return t.add(tr(L"CPU wird gebremst", L"CPU is being held back"));
            case Rule::VramFull: return t.add(tr(L"VRAM voll, die GPU wartet auf Daten", L"VRAM full, the GPU waits for data"));
            case Rule::MemoryPressure: return t.add(f.ramFull ? tr(L"RAM voll, Windows lagert aus", L"RAM full, Windows is paging") : tr(L"Speicherzusage fast ausgeschöpft", L"Commit limit almost reached"));
            case Rule::DiskSlow: return drive(s, f.device).add(tr(L" kommt nicht hinterher", L" can't keep up"));
            case Rule::CpuSingleCore: return t.add(tr(L"Ein CPU-Kern am Anschlag, die GPU wartet", L"One CPU core maxed out, the GPU waits"));
            case Rule::NetErrors: return t.add(tr(L"Das Netzwerk verliert Pakete", L"The network is losing packets"));
            default: break;
        }
    }
    if (d.sensorLoss) return t.add(s.gpu.engines == Avail::Failed ? tr(L"GPU-Werte fehlen", L"GPU readings missing") : s.cpu.load == Avail::Failed ? tr(L"CPU-Werte fehlen", L"CPU readings missing") : tr(L"RAM-Werte fehlen", L"RAM readings missing"));
    switch (d.load) {
        case Load::Idle: return t.add(tr(L"System im Leerlauf", L"System idle"));
        case Load::Gpu: return t.add(tr(L"GPU voll ausgelastet, kein Engpass", L"GPU fully used, no bottleneck"));
        case Load::Cpu: return t.add(tr(L"CPU voll ausgelastet, kein Engpass", L"CPU fully used, no bottleneck"));
        case Load::Net: return t.add(tr(L"Leitung voll genutzt, kein Engpass", L"Connection fully used, no bottleneck"));
        case Load::Disk: return t.add(tr(L"Laufwerk voll beschäftigt, kein Engpass", L"Drive fully busy, no bottleneck"));
        default: return t.add(tr(L"Kein Engpass", L"No bottleneck"));
    }
}

Story welcome() {
    Story st;
    st.title.add(tr(L"Show Me läuft neben der Uhr", L"Show Me runs next to the clock"));
    auto line = [&](int i, Icon icon, const wchar_t* text) { st.line[i].icon = icon; st.line[i].text.add(text); };
    line(0, Icon::Cpu, tr(L"Klick auf das Symbol öffnet diese Übersicht", L"Click the icon to open this overview"));
    line(1, Icon::Controller, tr(L"Rechtsklick zeigt Einstellungen und Beenden", L"Right-click for settings and quit"));
    line(2, Icon::Copy, tr(L"Verdeckt? Pfeil neben der Uhr öffnen, Symbol herausziehen", L"Hidden? Open the arrow by the clock, drag the icon out"));
    return st;
}

Story describe(const Reading& r) {
    const ViewData& v = r.v;
    const Snapshot& s = v.s;
    const Finding& f = v.d.finding;
    Story st;
    st.title = headline(s, v.d);
    st.severity = f.severity;

    auto line = [&](int i, Icon icon) -> Text& {
        st.line[i].icon = icon;
        return st.line[i].text;
    };
    auto consumer = [&](int i, By by) {
        Text& t = line(i, Icon::Proc);
        const ProcessRow* p = v.largest(by);
        if (!p) { t.add(tr(L"Verbraucher werden ermittelt", L"Finding the top consumers")); return; }
        t.add(plainName(p->name).c_str());
        switch (by) {
            case By::Cpu: percent(t.add(tr(L" nutzt ", L" uses ")), p->cpu).add(tr(L" der CPU", L" of the CPU")); break;
            case By::Memory: t.add(tr(L" belegt ", L" uses ")).add(formatGb(p->memGb).c_str()); break;
            case By::Vram: t.add(tr(L" belegt ", L" uses ")).add(formatGb(p->vramGb).c_str()); break;
            case By::Gpu: percent(t.add(tr(L" rechnet mit ", L" uses ")), p->gpu).add(tr(L"", L" of the GPU")); break;
            case By::Io: t.add(tr(L" liest und schreibt ", L" reads and writes ")).add(formatRate(p->ioRead + p->ioWrite).c_str()); break;
            case By::HardFaults: t.add(tr(L" lädt ", L" reads ")).number(p->hardFaults, 0).add(tr(L" Seiten je Sekunde nach", L" pages per second back in")); break;
        }
    };

    if (v.paused) {
        st.title = {}; st.title.add(tr(L"Messung angehalten", L"Measuring paused"));
        st.severity = Severity::None;
        line(0, Icon::Pause).add(tr(L"Es werden keine Werte gelesen", L"No readings are being taken"));
        line(1, Icon::Clock).add(tr(L"Die Verläufe zeigen den letzten Stand", L"The graphs show the last state"));
        line(2, Icon::Off).add(tr(L"Fortsetzen über Rechtsklick auf das Symbol", L"Right-click the icon to resume"));
        st.sentence = st.line[0].text;
        return st;
    }
    if (v.h.newest() < 0) {
        st.title = {}; st.title.add(tr(L"Messung startet", L"Measuring starts"));
        line(0, Icon::Clock).add(tr(L"Erste Werte in wenigen Sekunden", L"First readings in a few seconds"));
        return st;
    }

    if (f.severity != Severity::None) {
        st.cause = causeOf(f.rule);
        st.causeAge = static_cast<int>(std::max<int64_t>(0, v.h.newest() - f.since));
        const Text age = formatDuration(st.causeAge);
        const bool guess = f.evidence == Evidence::Suspected;
        auto cause = [&](Icon icon) -> Text& { st.line[0].cause = !guess; Text& t = line(0, icon); if (guess) t.add(tr(L"Vermutlich ", L"Probably ")); return t; };
        auto clockDrop = [&](int i) {
            Text& t = line(i, Icon::Clock);
            if (has(f.before) && has(f.after) && f.after < f.before) t.add(tr(L"Takt von ", L"Clock fell from ")).number(f.before, 0).add(tr(L" auf ", L" to ")).number(f.after, 0).add(kNb).add(tr(L"MHz gefallen", L"MHz"));
            else if (has(f.after)) t.add(tr(L"Takt bei ", L"Clock at ")).number(f.after, 0).add(kNb).add(L"MHz");
            else t.add(tr(L"Takt nicht messbar", L"Clock can't be measured"));
        };
        switch (f.rule) {
            case Rule::VramFull: {
                st.affected = Resource::Gpu;
                sustained(cause(Icon::Vram), L"VRAM", f.value, age);
                if (has(f.before)) percent(line(1, Icon::Gpu).add(tr(L"GPU-Last von ", L"GPU load fell from ")).percent(f.before).add(tr(L" auf ", L" to ")), f.after).add(tr(L" gefallen", L""));
                else line(1, Icon::Copy).add(tr(L"Daten wandern über PCIe in den RAM und zurück", L"Data moves over PCIe to RAM and back"));
                consumer(2, By::Vram);
                if (const ProcessRow* p = v.largest(By::Vram)) st.sentence.add(plainName(p->name).c_str()).add(tr(L" belegt ", L" uses ")).number(p->vramGb, 1).add(tr(L" von ", L" of ")).add(formatGb(s.gpu.vramGb).c_str()).add(L". ");
                st.sentence.add(tr(L"Was nicht passt, wandert über PCIe in den RAM und zurück.", L"What doesn't fit moves over PCIe to RAM and back."));
                break;
            }
            case Rule::GpuThermal:
                st.affected = Resource::Gpu;
                cause(Icon::Temp).add(tr(L"GPU bei ", L"GPU at ")).number(f.value, 0).add(kNb).add(L"°C");
                clockDrop(1);
                consumer(2, By::Gpu);
                st.sentence.add(tr(L"Der Treiber meldet eine Temperaturgrenze. Kühlung und Luftstrom prüfen.", L"The driver reports a temperature limit. Check cooling and airflow."));
                break;
            case Rule::GpuHardware:
                st.affected = Resource::Gpu;
                cause(Icon::Power).add(tr(L"Der Treiber meldet eine Schutzgrenze der Karte", L"The driver reports a protection limit of the card"));
                clockDrop(1);
                line(2, Icon::Warn).add(tr(L"Stromversorgung und Kühlung prüfen", L"Check power supply and cooling"));
                st.sentence.add(tr(L"Die Karte schützt sich selbst. Stromversorgung und Kühlung prüfen.", L"The card is protecting itself. Check power supply and cooling."));
                break;
            case Rule::CpuLimited:
                sustained(cause(Icon::Cpu), tr(L"Leistungsgrenze", L"Performance limit"), f.value, age);
                clockDrop(1);
                consumer(2, By::Cpu);
                st.sentence.add(tr(L"Firmware oder Energieplan begrenzen den Prozessor, oft wegen Temperatur oder Netzteil.", L"Firmware or the power plan limits the processor, often because of temperature or power supply."));
                break;
            case Rule::CpuSingleCore:
                st.affected = Resource::Gpu;
                percent(cause(Icon::Cpu).add(tr(L"bremst ein Kern mit ", L"one core is the limit at ")), f.value);
                percent(line(1, Icon::Gpu).add(tr(L"GPU nur zu ", L"GPU only ")), f.after).add(tr(L" ausgelastet", L" busy"));
                consumer(2, By::Cpu);
                st.sentence.add(tr(L"Diese Arbeit lässt sich vermutlich nicht auf mehr Kerne verteilen. Höherer Kerntakt hilft, mehr Kerne nicht.", L"This work probably can't be spread over more cores. A higher core clock helps, more cores don't."));
                break;
            case Rule::MemoryExhausted:
                percent(cause(Icon::Ram).add(tr(L"Commit bei ", L"Commit at ")), f.value).add(tr(L" von ", L" of ")).add(formatGb(s.mem.commitLimitGb).c_str());
                line(1, Icon::Warn).add(tr(L"Programme können abstürzen", L"Programs may crash"));
                consumer(2, By::Memory);
                st.sentence.add(tr(L"Windows kann kaum noch Speicher zusagen. Programme schließen, bevor sie abstürzen.", L"Windows can hardly commit any more memory. Close programs before they crash."));
                break;
            case Rule::MemoryPressure:
                sustained(cause(Icon::Ram), f.ramFull ? L"RAM" : L"Commit", f.value, age);
                if (f.ramFull) line(1, Icon::Disk).number(f.after, 0).add(tr(L" Seiten je Sekunde vom Laufwerk nachgeladen", L" pages per second read back from the drive"));
                else line(1, Icon::Ram).add(formatGb(s.mem.commitLimitGb - s.mem.commitGb).c_str()).add(tr(L" bis zur Grenze", L" left before the limit"));
                consumer(2, By::Memory);
                st.sentence.add(f.ramFull ? tr(L"Windows ersetzt fehlenden RAM durch das Laufwerk. Das bremst alle Programme.", L"Windows uses the drive in place of missing RAM. That slows down every program.") : tr(L"Wird die Grenze erreicht, scheitern neue Speicheranforderungen.", L"Once the limit is reached, new memory requests fail."));
                break;
            case Rule::DiskSlow:
                cause(Icon::Disk).add(tr(L"Seit ", L"Busy for ")).add(age.c_str()).add(tr(L" durchgehend beschäftigt", L" without a break"));
                line(1, Icon::Clock).add(tr(L"Ein Zugriff dauert ", L"One access takes ")).number(f.value, 0).add(kNb).add(L"ms");
                consumer(2, By::Io);
                st.sentence.add(tr(L"Viele kleine Zugriffe lasten das Laufwerk aus, obwohl wenig Daten fließen.", L"Many small accesses keep the drive busy although little data flows."));
                break;
            case Rule::DiskHot:
                cause(Icon::Temp).number(f.value, 0).add(kNb).add(tr(L"°C, Grenze des Laufwerks ", L"°C, drive limit ")).number(f.device >= 0 ? s.disk[f.device].tempCritC : kMissing, 0).add(kNb).add(L"°C");
                line(1, Icon::Disk).add(tr(L"Das Laufwerk kann sich selbst bremsen", L"The drive may slow itself down"));
                consumer(2, By::Io);
                st.sentence.add(tr(L"Das Laufwerk liegt über seiner eigenen Temperaturgrenze. Kühlung prüfen.", L"The drive is above its own temperature limit. Check cooling."));
                break;
            case Rule::DiskFailing:
                cause(Icon::Disk).add(tr(L"Das Laufwerk meldet selbst eine kritische Warnung", L"The drive itself reports a critical warning"));
                line(1, Icon::Warn).add(tr(L"Daten jetzt sichern", L"Back up your data now"));
                if (f.device >= 0) percent(percent(line(2, Icon::Engine).add(tr(L"Verschleiß ", L"Wear ")), s.disk[f.device].wearPercent).add(tr(L", Reserve ", L", spare ")), s.disk[f.device].sparePercent);
                st.sentence.add(tr(L"Daten jetzt sichern und das Laufwerk ersetzen.", L"Back up your data now and replace the drive."));
                break;
            case Rule::NetErrors:
                cause(Icon::Net).number(f.value, 0).add(tr(L" Fehler oder verworfene Pakete je Sekunde", L" errors or dropped packets per second"));
                line(1, Icon::Net).add(tr(L"Übertragungen werden wiederholt und langsamer", L"Transfers are repeated and get slower"));
                line(2, Icon::Warn).add(tr(L"Kabel, Anschluss und Treiber prüfen", L"Check cable, port and driver"));
                st.sentence.add(tr(L"Verlorene Pakete werden wiederholt. Kabel, Anschluss und Treiber prüfen.", L"Lost packets are sent again. Check cable, port and driver."));
                break;
            default: break;
        }
        if (!st.sentence.size()) st.sentence = st.line[0].text;
        return st;
    }

    if (v.d.sensorLoss) {
        const bool gpu = s.gpu.engines == Avail::Failed, cpu = s.cpu.load == Avail::Failed;
        const Metric m = gpu ? Metric::Gpu3D : cpu ? Metric::CpuTotal : Metric::MemUsed;
        int age = 0;
        while (age < History::kSeconds - 1 && !has(v.h.at(idx(m), age))) ++age;
        st.title.add(tr(L" seit ", L" for ")).add(formatDuration(age).c_str());
        line(0, Icon::Warn).add(gpu ? tr(L"Der Grafiktreiber antwortet nicht", L"The graphics driver isn't responding") : tr(L"Windows liefert diese Werte nicht", L"Windows isn't providing these readings"));
        line(1, Icon::Gpu).add(gpu ? tr(L"Betroffen: GPU, VRAM und PCIe", L"Affected: GPU, VRAM and PCIe") : cpu ? tr(L"Betroffen: CPU", L"Affected: CPU") : tr(L"Betroffen: RAM", L"Affected: RAM"));
        if (!gpu) st.line[1].icon = cpu ? Icon::Cpu : Icon::Ram;
        line(2, Icon::Clock).add(tr(L"Nächster Versuch läuft automatisch", L"Trying again automatically"));
        st.sentence.add(st.line[0].text.c_str()).add(L". ").add(tr(L"Show Me versucht es weiter.", L"Show Me keeps trying."));
        return st;
    }

    const Text since = formatDuration(static_cast<int>(std::max<int64_t>(0, v.h.newest() - v.d.loadSince)));
    auto freeRam = [&](int i) { line(i, Icon::Ram).add(tr(L"RAM frei: ", L"RAM free: ")).add(formatGb(s.mem.availableGb).c_str()); };
    auto freeVram = [&](int i) {
        const float used = s.at(Metric::GpuVramGb);
        line(i, Icon::Vram).add(tr(L"VRAM frei: ", L"VRAM free: ")).add(formatGb(has(used) ? std::max(0.0, s.gpu.vramGb - used) : kMissing).c_str());
    };
    switch (v.d.load) {
        case Load::Gpu:
            sustained(line(0, Icon::Gpu), L"GPU", r.gpu(), since);
            freeVram(1); consumer(2, By::Gpu);
            break;
        case Load::Cpu:
            sustained(line(0, Icon::Cpu), L"CPU", r.load(Resource::Cpu), since);
            freeRam(1); consumer(2, By::Cpu);
            break;
        case Load::Net:
            line(0, Icon::Net).add(tr(L"Leitung seit ", L"Connection busy for ")).add(since.c_str()).add(tr(L" ausgelastet", L" busy"));
            line(1, Icon::Net).add(tr(L"Laden ", L"Down ")).add(formatNet(r.net(NetMetric::Down)).c_str()).add(tr(L", Senden ", L", up ")).add(formatNet(r.net(NetMetric::Up)).c_str());
            consumer(2, By::Cpu);
            break;
        case Load::Disk:
            line(0, Icon::Disk).add(tr(L"Laufwerk seit ", L"Drive busy for ")).add(since.c_str()).add(tr(L" durchgehend beschäftigt", L" without a break"));
            line(1, Icon::Clock).add(tr(L"Ein Zugriff dauert ", L"One access takes ")).number(r.disk(DiskMetric::Latency), 1).add(kNb).add(L"ms");
            consumer(2, By::Io);
            break;
        default:
            percent(percent(line(0, Icon::Cpu).add(L"CPU "), r.load(Resource::Cpu)).add(L", GPU "), r.gpu());
            freeRam(1); consumer(2, By::Cpu);
            break;
    }
    st.sentence.add(st.line[0].text.c_str()).add(L". ").add(st.line[1].text.c_str()).add(L".");
    return st;
}

} // namespace showme
