#include "analysis/diagnosis.h"
#include <algorithm>

namespace showme {

namespace {

constexpr Metric kGpuUnits[] = {Metric::Gpu3D, Metric::GpuCompute, Metric::GpuEncode, Metric::GpuDecode};

float larger(float a, float b) { return !has(a) ? b : !has(b) ? a : std::max(a, b); }
bool over(float v, float limit) { return has(v) && v >= limit; }
bool under(float v, float limit) { return has(v) && v < limit; }

float mean(const History& h, Metric m, int seconds) { return h.window(idx(m), seconds).mean; }

// Mittelwert der Sekunden [from, from + seconds) vor der jüngsten Messung.
float meanBefore(const History& h, Metric m, int from, int seconds) {
    double sum = 0;
    int n = 0;
    for (int age = from; age < from + seconds; ++age) {
        const float v = h.at(idx(m), age);
        if (has(v)) { sum += v; ++n; }
    }
    return n >= seconds / 2 ? static_cast<float>(sum / n) : kMissing;
}

} // namespace

float gpuLoad(const Snapshot& s) {
    float v = kMissing;
    for (Metric m : kGpuUnits) v = larger(v, s.at(m));
    return v;
}

float gpuLoad(const History& h, int seconds) {
    float v = kMissing;
    for (Metric m : kGpuUnits) v = larger(v, mean(h, m, seconds));
    return v;
}

double netLimit(double internetMbit, double linkMbit, float rate) {
    return internetMbit > 0 && !over(rate, static_cast<float>(internetMbit * 1.25)) ? internetMbit : linkMbit;
}

double netScale(const History& h, const Thresholds& limits, const Snapshot& s, int net, NetMetric m) {
    const bool down = m == NetMetric::Down;
    const double internet = down ? limits.internetDownMbit : limits.internetUpMbit, link = down ? s.net[net].linkDown : s.net[net].linkUp;
    // Erst was vier Sekunden anhält, ist das Heimnetz; eine einzelne Spitze darf die volle Internetleitung nicht verdecken.
    // Vier, weil volle Auslastung frühestens drei Sekunden nach der ersten Messung gemeldet wird.
    for (int age = 0, run = 0; age < 60; ++age) {
        const float v = h.at(idx(net, m), age);
        run = netLimit(internet, link, v) == internet ? 0 : run + 1;
        if (run == 4) return link;
    }
    return internet > 0 ? internet : link;
}

void Analyzer::reset(int64_t slot) {
    for (State& s : state_) s = {};
    candidate_ = Load::Normal;
    candidateSince_ = movedAt_ = -1;
    result_ = {};
    result_.loadSince = slot;
}

void Analyzer::follow(const Moves& m) {
    if (!m.any) return;
    for (int i = 0; i < static_cast<int>(Rule::Count); ++i) {
        const Rule r = static_cast<Rule>(i);
        const bool net = r == Rule::NetErrors;
        if (!net && r != Rule::DiskFailing && r != Rule::DiskHot && r != Rule::DiskSlow) continue;
        State& st = state_[i];
        if (st.device < 0) continue;
        const int now = net ? m.netNow(st.device) : m.diskNow(st.device);
        if (now < 0) st = {}; else st.device = st.finding.device = now;
    }
}

void Analyzer::judge(Rule r, int64_t slot, bool enter, bool stay, int enterSeconds, int leaveSeconds, const Finding& f) {
    State& st = state_[static_cast<int>(r)];
    if (enter && f.device != st.device) {
        // Ein anderes Gerät ist betroffen: Seine Dauer beginnt jetzt.
        if (st.on) st.finding.since = slot; else st.trueSince = -1;
        st.device = f.device;
    }
    if (!st.on) {
        if (!enter) { st.trueSince = -1; return; }
        if (st.trueSince < 0) st.trueSince = slot;
        if (slot - st.trueSince < enterSeconds) return;
        st.on = true;
        st.falseSince = -1;
        st.finding = f;
        st.finding.rule = r;
        st.finding.since = st.trueSince;
        return;
    }
    if (enter || stay) {
        st.falseSince = -1;
        const int64_t since = st.finding.since;
        const Evidence best = std::max(st.finding.evidence, f.evidence);
        st.finding = f;
        st.finding.rule = r;
        st.finding.since = since;
        st.finding.evidence = best;
        return;
    }
    if (st.falseSince < 0) st.falseSince = slot;
    if (slot - st.falseSince >= leaveSeconds) st = {};
}

const Diagnosis& Analyzer::update(const Snapshot& s, const History& h) {
    const int64_t t = s.slot;
    const Thresholds& L = limits_;
    // Nach einer Lücke, etwa Standby, gilt nichts von vorher als durchgehend.
    if (last_ >= 0 && t - last_ > 12) reset(t);
    last_ = t;
    const float gpu5 = gpuLoad(h, 5), gpu10 = gpuLoad(h, 10);

    // --- Laufwerke -------------------------------------------------------------------------
    {
        int failing = -1, hot = -1, slow = -1;
        bool slowStay = false;
        // Sind mehrere Laufwerke betroffen, bleibt der Befund beim zuerst gemeldeten.
        auto pick = [&](int& chosen, Rule r, int d) { if (chosen < 0 || d == state_[static_cast<int>(r)].device) chosen = d; };
        for (int d = 0; d < s.diskCount; ++d) {
            const DiskInfo& k = s.disk[d];
            // Bit 1 (Temperatur) meldet DiskHot; die übrigen Bits betreffen Verschleiß und Zuverlässigkeit.
            if (k.criticalWarning & ~0x02) pick(failing, Rule::DiskFailing, d);
            if (has(k.tempC) && has(k.tempCritC) && k.tempC >= k.tempCritC) pick(hot, Rule::DiskHot, d);
            const float active = h.window(idx(d, DiskMetric::Active), 8).mean;
            const History::Window access = h.window(idx(d, DiskMetric::Latency), 8);
            const float latency = access.mean;
            // Aufträge stehen an, aber acht Sekunden lang wird keiner fertig.
            const bool stuck = over(active, 95) && access.count >= 8 && access.max == 0 && over(h.window(idx(d, DiskMetric::Queue), 8).min, 1);
            const float rate = h.window(idx(d, DiskMetric::Read), 8).mean + h.window(idx(d, DiskMetric::Write), 8).mean;
            const float limit = k.ssd ? L.diskLatencySsdMs : L.diskLatencyHddMs;
            // „Geringer Durchsatz“ ist relativ: eine SSD unter 100 MB/s oder eine Festplatte unter 20 MB/s.
            const float weak = k.ssd ? 100.f : 20.f;
            if (stuck || (over(active, 95) && over(latency, limit) && under(rate, weak))) pick(slow, Rule::DiskSlow, d);
            if (d == state_[static_cast<int>(Rule::DiskSlow)].device) slowStay = stuck || (over(active, 80) && over(latency, limit * 0.6f));
        }
        Finding f{.severity = Severity::Critical, .evidence = Evidence::Confirmed, .device = failing};
        judge(Rule::DiskFailing, t, failing >= 0, false, 0, 0, f);
        f.device = hot;
        if (hot >= 0) f.value = s.disk[hot].tempC;
        judge(Rule::DiskHot, t, hot >= 0, false, 0, 60, f);
        const State& known = state_[static_cast<int>(Rule::DiskSlow)];
        const int d = known.on && slowStay ? known.device : slow;
        f = {.severity = Severity::Warning, .evidence = Evidence::Confirmed, .device = d};
        if (d >= 0) f.value = h.window(idx(d, DiskMetric::Latency), 8).mean;
        judge(Rule::DiskSlow, t, slow >= 0, slowStay, 5, 10, f);
    }

    // --- Arbeitsspeicher -------------------------------------------------------------------
    {
        const float commit = s.at(Metric::MemCommit), used = s.at(Metric::MemUsed);
        judge(Rule::MemoryExhausted, t, over(commit, 98), over(commit, 96), 3, 10,
              {.severity = Severity::Critical, .evidence = Evidence::Confirmed, .value = commit});
        const float faults = mean(h, Metric::MemHardFaults, 10), out = mean(h, Metric::MemPageOut, 10);
        const bool paging = over(faults, 1000) || (over(faults, 200) && over(out, 200));
        const bool still = over(faults, 200) || over(out, 200);
        const bool ramFull = over(used, 90) && (paging || still);
        judge(Rule::MemoryPressure, t, (over(used, 94) && paging) || over(commit, L.commitPercent),
              (over(used, 90) && still) || over(commit, L.commitPercent - 3), 5, 15,
              {.severity = Severity::Warning, .evidence = ramFull && paging ? Evidence::Confirmed : Evidence::Likely,
               .value = ramFull ? used : commit, .ramFull = ramFull, .after = faults});
    }

    // --- Drosselung ------------------------------------------------------------------------
    {
        const bool proof = s.gpu.vendor == Avail::Ok;
        const uint32_t why = proof ? s.gpu.throttle : 0;
        const float temp = s.at(Metric::GpuTemp), clock = s.at(Metric::GpuClock);
        const History::Window past = h.window(idx(Metric::GpuClock), 120);
        // Gesenkter Takt gehört zum Befund: Das Flag allein flackert auch ohne messbare Folge.
        // Besteht der Befund schon, gilt der Takt davor weiter: Nach zwei Minuten kennt der Verlauf nur noch den gesenkten.
        float top = past.max;
        for (Rule r : {Rule::GpuThermal, Rule::GpuUnclear}) if (const Finding* f = active(r)) top = larger(top, f->before);
        const bool slower = has(clock) && past.count > 5 && clock < top * 0.97f;
        Finding f{.severity = Severity::Warning, .evidence = slower ? Evidence::Confirmed : Evidence::Likely,
                  .value = temp, .before = top, .after = clock};
        judge(Rule::GpuThermal, t, (why & ThrottleThermal) != 0, (why & ThrottleThermal) != 0, 5, 15, f);
        const bool supply = (why & ThrottleSupply) != 0, unclear = (why & ThrottleUnclear) != 0;
        // Zwei Regeln: Endet das Stromproblem, darf seine Aussage nicht am unklaren Rest hängen bleiben.
        f.severity = Severity::Critical;
        f.evidence = Evidence::Confirmed;
        judge(Rule::GpuHardware, t, supply && over(gpu5, 20), supply, 3, 15, f);
        f.severity = Severity::Warning;
        f.evidence = Evidence::Likely;
        judge(Rule::GpuUnclear, t, unclear && slower && over(gpu5, 20), unclear && slower, 5, 15, f);
        const float hotAt = has(s.gpu.tempLimitC) ? std::min(L.gpuHotC, s.gpu.tempLimitC - 3) : L.gpuHotC;
        result_.wantsGpuProof = over(mean(h, Metric::GpuTemp, 5), hotAt);

        const float limit = mean(h, Metric::CpuLimit, 5);
        judge(Rule::CpuLimited, t, under(limit, 95) && over(mean(h, Metric::CpuTotal, 5), 30), under(limit, 98), 10, 15,
              {.severity = Severity::Warning, .evidence = Evidence::Confirmed, .value = limit, .after = s.at(Metric::CpuClock)});
    }

    // --- VRAM ------------------------------------------------------------------------------
    {
        const float vram = s.at(Metric::GpuVram);
        const float rx = mean(h, Metric::GpuPcieRx, 8), copy = mean(h, Metric::GpuCopy, 8);
        const bool pcie = has(rx) && has(s.gpu.pcieTheoretical) && rx >= s.gpu.pcieTheoretical * 0.15f;
        const float shared = s.at(Metric::GpuSharedGb), sharedThen = h.at(idx(Metric::GpuSharedGb), 60);
        const bool spilling = has(shared) && has(sharedThen) && shared - sharedThen >= 0.5f;
        const bool moving = pcie || over(copy, 10) || spilling;
        if (moving) movedAt_ = t;
        // Rechnet die GPU voll, wartet sie nicht. Voller Speicher allein ist kein Engpass, dafür müssen Daten wandern.
        // Grafik im Prozessor hat oft nur einen kleinen eigenen Speicher, der im Alltag voll ist.
        const bool waits = under(gpu10, 90) && s.gpu.vramGb >= 1.5, recent = movedAt_ >= 0 && t - movedAt_ <= 45;
        Finding f{.severity = Severity::Warning, .evidence = pcie || spilling ? Evidence::Likely : Evidence::Suspected, .value = vram};
        const State& st = state_[static_cast<int>(Rule::VramFull)];
        const int64_t began = st.on ? st.finding.since : st.trueSince;
        const int age = static_cast<int>(std::clamp<int64_t>(began < 0 ? 0 : t - began, 0, 500));
        // Die Last kann je nach Treiber unter 3D oder Compute stehen, deshalb zählt die höchste Einheit.
        f.after = gpu5;
        f.before = kMissing;
        for (Metric m : kGpuUnits) f.before = larger(f.before, meanBefore(h, m, age + 3, 20));
        if (!has(f.before) || !has(f.after) || f.before - f.after < 10) f.before = kMissing;  // keine belegte Folge
        judge(Rule::VramFull, t, over(vram, L.vramPercent) && moving && waits && over(gpu10, 5), over(vram, L.vramPercent - 3) && recent && waits, 5, 10, f);
    }

    // --- Einzelkern ------------------------------------------------------------------------
    {
        const float core = mean(h, Metric::CpuMaxCore, 10), total = mean(h, Metric::CpuTotal, 10);
        // Nur Zeichnen und Rechnen zählen: Wer ein Video ansieht oder aufnimmt, wartet auf nichts.
        const float render = larger(mean(h, Metric::Gpu3D, 10), mean(h, Metric::GpuCompute, 10));
        // Unter 15 % GPU-Last wartet niemand auf die GPU, dann ist ein voller Kern einfach Arbeit.
        const bool waits = over(render, 15) && under(render, 75) && under(gpu10, 90);
        // Ab drei vollen Threads verteilt sich die Arbeit schon; dann gilt die Aussage der ganzen CPU.
        const State& one = state_[static_cast<int>(Rule::CpuSingleCore)];
        const float full = one.on && one.finding.cores > 2 ? 80.f : 88.f;  // damit die Aussage nicht hin und her springt
        int busy = 0;
        for (int k = 0; over(core, 88) && k < s.cpu.logical; ++k) {
            float sum = 0;
            int known = 0;
            for (int a = 0; a < 10; ++a) if (const float v = h.core(k, a); has(v)) { sum += v; ++known; }
            busy += known && sum / static_cast<float>(known) >= full;
        }
        judge(Rule::CpuSingleCore, t, over(core, 95) && under(total, 80) && waits, over(core, 88) && over(render, 10) && under(render, 82) && under(total, 85), 10, 10,
              {.severity = Severity::Warning, .evidence = Evidence::Suspected, .value = core, .cores = std::max(1, busy), .after = render});
    }

    // --- Netz ------------------------------------------------------------------------------
    {
        // Mindestens zehn je Sekunde und ein Tausendstel aller Pakete, ab da werden Übertragungen spürbar langsamer.
        // Verwerfungen gehören bei hoher Last teils zum Normalbetrieb, deshalb belegen nur Fehler den Verlust.
        auto many = [](const NetInfo& n, float v) { return v >= 10 && (!has(n.packetsPerSec) || v >= n.packetsPerSec * 0.001f); };
        const int known = state_[static_cast<int>(Rule::NetErrors)].device;
        int bad = -1;
        for (int n = 0; n < s.netCount; ++n)
            if (!s.net[n].tunnel && many(s.net[n], s.net[n].errorsPerSec + s.net[n].discardsPerSec) && (bad < 0 || n == known)) bad = n;
        Finding f{.severity = Severity::Warning, .evidence = Evidence::Likely, .device = bad};
        if (bad >= 0) {
            f.value = s.net[bad].errorsPerSec + s.net[bad].discardsPerSec;
            if (many(s.net[bad], s.net[bad].errorsPerSec)) f.evidence = Evidence::Confirmed;
        }
        judge(Rule::NetErrors, t, bad >= 0, false, 5, 20, f);
    }

    judgeLoad(s, h);

    // Reihenfolge der Regeln ist die Rangfolge; kritisch schlägt Warnung.
    result_.finding = result_.second = {};
    result_.active = 0;
    for (const State& st : state_) {
        if (!st.on) continue;
        ++result_.active;
        if (st.finding.severity > result_.finding.severity) { result_.second = result_.finding; result_.finding = st.finding; }
        else if (st.finding.severity > result_.second.severity) result_.second = st.finding;
    }
    const bool core = s.cpu.load == Avail::Failed || s.mem.state == Avail::Failed;
    if (core || s.gpu.engines == Avail::Failed) { if (result_.lossSince < 0) result_.lossSince = t; }
    else if (s.gpu.engines == Avail::Ok) result_.lossSince = -1;
    // Ohne lesbare GPU, etwa in einer virtuellen Maschine, sollen die übrigen Aussagen nicht dauerhaft verdeckt sein.
    result_.sensorLoss = core || (s.gpu.engines == Avail::Failed && t - result_.lossSince < 120);
    return result_;
}

void Analyzer::judgeLoad(const Snapshot& s, const History& h) {
    const float gpu = gpuLoad(h, 5), cpu = mean(h, Metric::CpuTotal, 5);
    const bool wasGpu = result_.load == Load::Gpu, wasCpu = result_.load == Load::Cpu;
    Load now = Load::Normal;
    if (over(gpu, wasGpu ? 82.f : 90.f)) now = Load::Gpu;
    else if (over(cpu, wasCpu ? 82.f : 90.f)) now = Load::Cpu;
    else {
        bool busy = false;
        for (int n = 0; n < s.netCount && now == Load::Normal; ++n) {
            if (s.net[n].tunnel) continue;
            const float limit = limits_.netPercent - (result_.load == Load::Net ? 10.f : 0.f);
            const float d = h.window(idx(n, NetMetric::Down), 8).mean, u = h.window(idx(n, NetMetric::Up), 8).mean;
            const double down = netScale(h, limits_, s, n, NetMetric::Down), up = netScale(h, limits_, s, n, NetMetric::Up);
            if ((down > 0 && over(d, static_cast<float>(down * limit / 100))) || (up > 0 && over(u, static_cast<float>(up * limit / 100)))) now = Load::Net;
            busy |= (down > 0 && over(d, static_cast<float>(down * 0.25))) || (up > 0 && over(u, static_cast<float>(up * 0.25)));
        }
        for (int d = 0; d < s.diskCount; ++d) {
            const float active = h.window(idx(d, DiskMetric::Active), 8).mean;
            if (now == Load::Normal && over(active, result_.load == Load::Disk ? 80.f : 90.f)) now = Load::Disk;
            busy |= over(active, 25);
        }
        if (now == Load::Normal && !busy && under(gpu, 25) && under(cpu, 25)) now = Load::Idle;
    }
    if (now != candidate_ || candidateSince_ < 0) { candidate_ = now; candidateSince_ = s.slot; }
    if (candidate_ != result_.load && s.slot - candidateSince_ >= 3) {
        result_.load = candidate_;
        result_.loadSince = candidateSince_;
    }
}

} // namespace showme
