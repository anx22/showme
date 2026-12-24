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
    constexpr const wchar_t* n[] = {L"CPU", L"GPU", L"VRAM", L"RAM", L"PCIe", L"Laufwerk", L"Netz", L""};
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
    t.add(L"Laufwerk ");
    if (device >= 0 && device < s.diskCount) t.add(diskLabel(s.disk[device]).c_str());
    return t;
}

Text& percent(Text& t, float v) { return t.percent(v).add(kNb).add(L"%"); }

} // namespace

Text headline(const Snapshot& s, const Diagnosis& d) {
    Text t;
    const Finding& f = d.finding;
    if (f.severity != Severity::None) {
        switch (f.rule) {
            case Rule::DiskFailing: return drive(s, f.device).add(L" meldet einen Defekt");
            case Rule::DiskHot: return drive(s, f.device).add(L" ist zu heiß");
            case Rule::MemoryExhausted: return t.add(L"Speicher fast erschöpft");
            case Rule::GpuThermal: return t.add(L"GPU zu heiß, der Takt sinkt");
            case Rule::GpuHardware: return t.add(L"Hardware-Schutz senkt den GPU-Takt");
            case Rule::CpuLimited: return t.add(L"CPU wird gebremst");
            case Rule::VramFull: return t.add(L"VRAM voll, die GPU wartet auf Daten");
            case Rule::MemoryPressure: return t.add(f.evidence == Evidence::Confirmed ? L"RAM voll, Windows lagert aus" : L"Speicherzusage fast ausgeschöpft");
            case Rule::DiskSlow: return drive(s, f.device).add(L" kommt nicht hinterher");
            case Rule::CpuSingleCore: return t.add(L"Ein CPU-Kern am Anschlag, die GPU wartet");
            case Rule::NetErrors: return t.add(L"Das Netzwerk verliert Pakete");
            default: break;
        }
    }
    if (d.sensorLoss) return t.add(s.gpu.engines == Avail::Failed ? L"GPU-Werte fehlen" : s.cpu.load == Avail::Failed ? L"CPU-Werte fehlen" : L"RAM-Werte fehlen");
    switch (d.load) {
        case Load::Idle: return t.add(L"System im Leerlauf");
        case Load::Gpu: return t.add(L"GPU voll ausgelastet, kein Engpass");
        case Load::Cpu: return t.add(L"CPU voll ausgelastet, kein Engpass");
        case Load::Net: return t.add(L"Leitung voll genutzt, kein Engpass");
        case Load::Disk: return t.add(L"Laufwerk voll beschäftigt, kein Engpass");
        default: return t.add(L"Kein Engpass");
    }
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
        if (!p) { t.add(L"Verbraucher werden ermittelt"); return; }
        t.add(plainName(p->name).c_str());
        switch (by) {
            case By::Cpu: percent(t.add(L" nutzt "), p->cpu).add(L" der CPU"); break;
            case By::Memory: t.add(L" belegt ").add(formatGb(p->memGb).c_str()); break;
            case By::Vram: t.add(L" belegt ").add(formatGb(p->vramGb).c_str()); break;
            case By::Gpu: percent(t.add(L" rechnet mit "), p->gpu); break;
            case By::Io: t.add(L" liest und schreibt ").add(formatRate(p->ioRead + p->ioWrite).c_str()); break;
            case By::HardFaults: t.add(L" lädt ").number(p->hardFaults, 0).add(L" Seiten je Sekunde nach"); break;
        }
    };

    if (v.paused) {
        st.title = {}; st.title.add(L"Messung angehalten");
        st.severity = Severity::None;
        line(0, Icon::Pause).add(L"Es werden keine Werte gelesen");
        line(1, Icon::Clock).add(L"Die Verläufe zeigen den letzten Stand");
        line(2, Icon::Off).add(L"Fortsetzen über Rechtsklick auf das Symbol");
        st.sentence = st.line[0].text;
        return st;
    }
    if (v.h.newest() < 0) {
        st.title = {}; st.title.add(L"Messung startet");
        line(0, Icon::Clock).add(L"Erste Werte in wenigen Sekunden");
        return st;
    }

    if (f.severity != Severity::None) {
        st.cause = causeOf(f.rule);
        st.causeAge = static_cast<int>(std::max<int64_t>(0, v.h.newest() - f.since));
        const Text age = formatDuration(st.causeAge);
        const bool guess = f.evidence == Evidence::Suspected;
        auto cause = [&](Icon icon) -> Text& { st.line[0].cause = !guess; Text& t = line(0, icon); if (guess) t.add(L"Vermutlich "); return t; };
        auto clockDrop = [&](int i) {
            Text& t = line(i, Icon::Clock);
            if (has(f.before) && has(f.after) && f.after < f.before) t.add(L"Takt von ").number(f.before, 0).add(L" auf ").number(f.after, 0).add(kNb).add(L"MHz gefallen");
            else if (has(f.after)) t.add(L"Takt bei ").number(f.after, 0).add(kNb).add(L"MHz");
            else t.add(L"Takt nicht messbar");
        };
        switch (f.rule) {
            case Rule::VramFull: {
                st.affected = Resource::Gpu;
                percent(cause(Icon::Vram).add(L"VRAM seit ").add(age.c_str()).add(L" bei "), f.value);
                if (has(f.before)) percent(line(1, Icon::Gpu).add(L"GPU-Last von ").percent(f.before).add(L" auf "), f.after).add(L" gefallen");
                else line(1, Icon::Copy).add(L"Daten wandern über PCIe in den RAM und zurück");
                consumer(2, By::Vram);
                if (const ProcessRow* p = v.largest(By::Vram)) st.sentence.add(plainName(p->name).c_str()).add(L" belegt ").number(p->vramGb, 1).add(L" von ").add(formatGb(s.gpu.vramGb).c_str()).add(L". ");
                st.sentence.add(L"Was nicht passt, wandert über PCIe in den RAM und zurück.");
                break;
            }
            case Rule::GpuThermal:
                st.affected = Resource::Gpu;
                cause(Icon::Temp).add(L"GPU bei ").number(f.value, 0).add(kNb).add(L"°C");
                clockDrop(1);
                consumer(2, By::Gpu);
                st.sentence.add(L"Der Treiber meldet eine Temperaturgrenze. Kühlung und Luftstrom prüfen.");
                break;
            case Rule::GpuHardware:
                st.affected = Resource::Gpu;
                cause(Icon::Power).add(L"Der Treiber meldet eine Schutzgrenze der Karte");
                clockDrop(1);
                line(2, Icon::Warn).add(L"Stromversorgung und Kühlung prüfen");
                st.sentence.add(L"Die Karte schützt sich selbst. Stromversorgung und Kühlung prüfen.");
                break;
            case Rule::CpuLimited:
                percent(cause(Icon::Cpu).add(L"Leistungsgrenze seit ").add(age.c_str()).add(L" bei "), f.value);
                clockDrop(1);
                consumer(2, By::Cpu);
                st.sentence.add(L"Firmware oder Energieplan begrenzen den Prozessor, oft wegen Temperatur oder Netzteil.");
                break;
            case Rule::CpuSingleCore:
                st.affected = Resource::Gpu;
                percent(cause(Icon::Cpu).add(L"bremst ein Kern mit "), f.value);
                percent(line(1, Icon::Gpu).add(L"GPU nur zu "), f.after).add(L" ausgelastet");
                consumer(2, By::Cpu);
                st.sentence.add(L"Diese Arbeit lässt sich vermutlich nicht auf mehr Kerne verteilen. Höherer Kerntakt hilft, mehr Kerne nicht.");
                break;
            case Rule::MemoryExhausted:
                percent(cause(Icon::Ram).add(L"Commit bei "), f.value).add(L" von ").add(formatGb(s.mem.commitLimitGb).c_str());
                line(1, Icon::Warn).add(L"Programme können abstürzen");
                consumer(2, By::Memory);
                st.sentence.add(L"Windows kann kaum noch Speicher zusagen. Programme schließen, bevor sie abstürzen.");
                break;
            case Rule::MemoryPressure:
                percent(cause(Icon::Ram).add(f.evidence == Evidence::Confirmed ? L"RAM seit " : L"Commit seit ").add(age.c_str()).add(L" bei "), f.value);
                if (f.evidence == Evidence::Confirmed) line(1, Icon::Disk).number(f.after, 0).add(L" Seiten je Sekunde vom Laufwerk nachgeladen");
                else line(1, Icon::Ram).add(formatGb(s.mem.commitLimitGb - s.mem.commitGb).c_str()).add(L" bis zur Grenze");
                consumer(2, By::Memory);
                st.sentence.add(f.evidence == Evidence::Confirmed ? L"Windows ersetzt fehlenden RAM durch das Laufwerk. Das bremst alle Programme." : L"Wird die Grenze erreicht, scheitern neue Speicheranforderungen.");
                break;
            case Rule::DiskSlow:
                cause(Icon::Disk).add(L"Seit ").add(age.c_str()).add(L" durchgehend beschäftigt");
                line(1, Icon::Clock).add(L"Ein Zugriff dauert ").number(f.value, 0).add(kNb).add(L"ms");
                consumer(2, By::Io);
                st.sentence.add(L"Viele kleine Zugriffe lasten das Laufwerk aus, obwohl wenig Daten fließen.");
                break;
            case Rule::DiskHot:
                cause(Icon::Temp).number(f.value, 0).add(kNb).add(L"°C, Grenze des Laufwerks ").number(f.device >= 0 ? s.disk[f.device].tempCritC : kMissing, 0).add(kNb).add(L"°C");
                line(1, Icon::Disk).add(L"Das Laufwerk kann sich selbst bremsen");
                consumer(2, By::Io);
                st.sentence.add(L"Das Laufwerk liegt über seiner eigenen Temperaturgrenze. Kühlung prüfen.");
                break;
            case Rule::DiskFailing:
                cause(Icon::Disk).add(L"Das Laufwerk meldet selbst eine kritische Warnung");
                line(1, Icon::Warn).add(L"Daten jetzt sichern");
                if (f.device >= 0) percent(percent(line(2, Icon::Engine).add(L"Verschleiß "), s.disk[f.device].wearPercent).add(L", Reserve "), s.disk[f.device].sparePercent);
                st.sentence.add(L"Daten jetzt sichern und das Laufwerk ersetzen.");
                break;
            case Rule::NetErrors:
                cause(Icon::Net).number(f.value, 0).add(L" Fehler oder verworfene Pakete je Sekunde");
                line(1, Icon::Net).add(L"Übertragungen werden wiederholt und langsamer");
                line(2, Icon::Warn).add(L"Kabel, Anschluss und Treiber prüfen");
                st.sentence.add(L"Verlorene Pakete werden wiederholt. Kabel, Anschluss und Treiber prüfen.");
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
        st.title.add(L" seit ").add(formatDuration(age).c_str());
        line(0, Icon::Warn).add(gpu ? L"Der Grafiktreiber antwortet nicht" : L"Windows liefert diese Werte nicht");
        line(1, Icon::Gpu).add(gpu ? L"Betroffen: GPU, VRAM und PCIe" : cpu ? L"Betroffen: CPU" : L"Betroffen: RAM");
        if (!gpu) st.line[1].icon = cpu ? Icon::Cpu : Icon::Ram;
        line(2, Icon::Clock).add(L"Nächster Versuch läuft automatisch");
        st.sentence.add(st.line[0].text.c_str()).add(L". ").add(L"Show Me versucht es weiter.");
        return st;
    }

    const Text since = formatDuration(static_cast<int>(std::max<int64_t>(0, v.h.newest() - v.d.loadSince)));
    auto freeRam = [&](int i) { line(i, Icon::Ram).add(L"RAM frei: ").add(formatGb(s.mem.availableGb).c_str()); };
    auto freeVram = [&](int i) {
        const float used = s.at(Metric::GpuVramGb);
        line(i, Icon::Vram).add(L"VRAM frei: ").add(formatGb(has(used) ? std::max(0.0, s.gpu.vramGb - used) : kMissing).c_str());
    };
    switch (v.d.load) {
        case Load::Gpu:
            percent(line(0, Icon::Gpu).add(L"GPU seit ").add(since.c_str()).add(L" bei "), r.gpu());
            freeVram(1); consumer(2, By::Gpu);
            break;
        case Load::Cpu:
            percent(line(0, Icon::Cpu).add(L"CPU seit ").add(since.c_str()).add(L" bei "), r.load(Resource::Cpu));
            freeRam(1); consumer(2, By::Cpu);
            break;
        case Load::Net:
            line(0, Icon::Net).add(L"Leitung seit ").add(since.c_str()).add(L" ausgelastet");
            line(1, Icon::Net).add(L"Laden ").add(formatNet(r.net(NetMetric::Down)).c_str()).add(L", Senden ").add(formatNet(r.net(NetMetric::Up)).c_str());
            consumer(2, By::Cpu);
            break;
        case Load::Disk:
            line(0, Icon::Disk).add(L"Laufwerk seit ").add(since.c_str()).add(L" durchgehend beschäftigt");
            line(1, Icon::Clock).add(L"Ein Zugriff dauert ").number(r.disk(DiskMetric::Latency), 1).add(kNb).add(L"ms");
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
