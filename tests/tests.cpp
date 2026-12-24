// Tests ohne Fremdbibliothek: Verlauf, Zahlenformat, Einstellungen, Tray-Wahl und jede Diagnoseregel mit Gegenprobe.
#include <cstdio>
#include <cwchar>
#include <memory>
#include "analysis/diagnosis.h"
#include "core/format.h"
#include "core/history.h"
#include "core/settings.h"
#include "sensors/cpu_temp.h"
#include "sensors/nvidia.h"
#include "ui/model.h"
#include "ui/tray_icon.h"
#include "ui/view.h"

using namespace showme;

namespace {

int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; printf("FEHLER %s:%d  %s\n", __FILE__, __LINE__, #x); } } while (0)

void textIs(const Text& t, const wchar_t* expected, int line) {
    ++g_checks;
    if (wcscmp(t.c_str(), expected)) { ++g_failed; printf("FEHLER Zeile %d: \"%ls\" statt \"%ls\"\n", line, t.c_str(), expected); }
}
#define TEXT_IS(t, e) textIs(t, e, __LINE__)

void formats() {
    TEXT_IS(Text{}.number(1234567.891, 1), L"1.234.567,9");
    TEXT_IS(Text{}.number(-0.04, 1), L"0,0");
    TEXT_IS(Text{}.number(-3.25, 1), L"\x2212" L"3,3");
    TEXT_IS(Text{}.number(kMissing, 1), L"\x2013");
    TEXT_IS(Text{}.number(999.96, 1), L"1.000,0");
    TEXT_IS(Text{}.scaled(9.94), L"9,9");
    TEXT_IS(Text{}.scaled(9.96), L"10");
    TEXT_IS(Text{}.scaled(0), L"0");
    TEXT_IS(formatRate(310), L"310 MB/s");
    TEXT_IS(formatRate(21400), L"21,4 GB/s");
    TEXT_IS(formatNet(42), L"42 Mbit/s");
    TEXT_IS(formatNet(1000), L"1 Gbit/s");
    TEXT_IS(formatNet(2500), L"2,5 Gbit/s");
    TEXT_IS(formatGb(78.21), L"78,2 GB");
    TEXT_IS(formatAgo(22), L"vor 22 s");
    english = true;
    TEXT_IS(Text{}.number(1234567.891, 1), L"1,234,567.9");
    TEXT_IS(formatRate(21400), L"21.4 GB/s");
    TEXT_IS(formatAgo(180), L"3 min ago");
    TEXT_IS(Text{}.percent(98).add(percentSign()), L"98%");
    english = false;
    TEXT_IS(formatDuration(119), L"119 s");
    TEXT_IS(formatDuration(120), L"2 min");
    Text full;
    for (int i = 0; i < 400; ++i) full.add(L'x');
    CHECK(full.size() == 159);
}

void history() {
    auto h = std::make_unique<History>();
    float v[kMetricCount];
    for (float& x : v) x = 1;
    CHECK(!has(h->at(0, 0)));
    h->push(10, 1, v);
    v[0] = 2; h->push(11, 1, v);
    v[0] = 6; h->push(13, 2, v);                    // deckt 12 und 13 ab
    CHECK(h->at(0, 0) == 6 && h->at(0, 1) == 6 && h->at(0, 2) == 2 && h->at(0, 3) == 1);
    v[0] = 9; h->push(20, 1, v);                    // 14 bis 19 fehlen und bleiben Lücken
    CHECK(h->at(0, 0) == 9 && !has(h->at(0, 1)) && !has(h->at(0, 6)) && h->at(0, 7) == 6);
    CHECK(h->window(0, 8).count == 2 && h->window(0, 8).mean == 7.5f && h->window(0, 8).min == 6);
    v[0] = 5; h->push(15, 1, v);                    // Rückwärtssprung wird ignoriert
    CHECK(h->newest() == 20 && h->at(0, 0) == 9);
    v[0] = 3; h->push(5000, 1, v);                  // Abstand größer als der ganze Puffer
    CHECK(h->at(0, 0) == 3 && h->window(0, History::kSeconds).count == 1);
    for (int s = 5001; s < 7000; ++s) { v[0] = static_cast<float>(s); h->push(s, 1, v); }
    CHECK(h->at(0, 599) == 6999 - 599 && !has(h->at(0, 600)));
    float load[2] = {50, 60};
    h->pushCores(6999, 1, load, 2);
    CHECK(h->core(1, 0) == 60 && !has(h->core(1, 1)));
    h->push(7000, 1, v);                            // Kernwerte fehlen: sie dürfen nicht als aktuell gelten
    CHECK(!has(h->core(1, 0)) && h->core(1, 1) == 60);
}

// Laufwerke A und B; C wird davor eingesteckt, dann verschwindet A. Jeder Verlauf bleibt bei seinem Gerät.
void moving() {
    auto h = std::make_unique<History>();
    auto a = std::make_unique<Snapshot>(), b = std::make_unique<Snapshot>();
    a->diskCount = 2; a->disk[0].id = 10; a->disk[1].id = 20; a->netCount = 1; a->net[0].luid = 7;
    a->value[idx(0, DiskMetric::Read)] = 1; a->value[idx(1, DiskMetric::Read)] = 2; a->value[idx(0, NetMetric::Down)] = 3; a->at(Metric::CpuTotal) = 4;
    h->push(1, 1, a->value);
    CHECK(!Moves(*a, *a).any && !Moves(*b, *a).any);
    *b = *a;
    b->diskCount = 3; b->disk[0].id = 30; b->disk[1].id = 10; b->disk[2].id = 20;
    Moves in(*a, *b);
    h->follow(in);
    CHECK(in.any && in.diskNow(0) == 1 && in.diskNow(1) == 2 && in.diskNow(-1) == -1 && in.netNow(0) == 0);
    CHECK(!has(h->at(idx(0, DiskMetric::Read), 0)) && h->at(idx(1, DiskMetric::Read), 0) == 1 && h->at(idx(2, DiskMetric::Read), 0) == 2);
    CHECK(h->at(idx(0, NetMetric::Down), 0) == 3 && h->at(idx(Metric::CpuTotal), 0) == 4);
    *a = *b;
    a->diskCount = 2; a->disk[0].id = 30; a->disk[1].id = 20; a->disk[2].id = 0; a->netCount = 0;
    Moves out(*b, *a);
    h->follow(out);
    CHECK(out.diskNow(1) == -1 && out.diskNow(2) == 1 && out.netNow(0) == -1);
    CHECK(h->at(idx(1, DiskMetric::Read), 0) == 2 && !has(h->at(idx(2, DiskMetric::Read), 0)) && !has(h->at(idx(0, NetMetric::Down), 0)));
}

// Speist einen erfundenen Verlauf ein. Nur hier im Test gibt es erfundene Werte.
struct Bench {
    Snapshot s;
    History h;
    Analyzer a{Thresholds{}};
    int64_t t = 0;
    Bench() {
        s.cpu.load = s.mem.state = s.gpu.engines = Avail::Ok;
        s.at(Metric::CpuTotal) = 10; s.at(Metric::CpuMaxCore) = 20; s.at(Metric::CpuLimit) = 100;
        s.at(Metric::MemUsed) = 50; s.at(Metric::MemCommit) = 40; s.at(Metric::MemHardFaults) = 0; s.at(Metric::MemPageOut) = 0;
        s.at(Metric::Gpu3D) = 5; s.at(Metric::GpuCopy) = 0; s.at(Metric::GpuVram) = 30; s.at(Metric::GpuSharedGb) = 0.2f; s.at(Metric::GpuTemp) = 50;
        s.gpu.vramGb = 16;
        s.at(Metric::GpuCompute) = s.at(Metric::GpuEncode) = s.at(Metric::GpuDecode) = 0;
        s.disk[0].id = 1; s.net[0].luid = 1;
        s.diskCount = 1; s.disk[0].ssd = true;
        disk(0, 0, 0);
        s.netCount = 1; s.net[0].linkDown = s.net[0].linkUp = 1000;
        s.value[idx(0, NetMetric::Down)] = 1; s.value[idx(0, NetMetric::Up)] = 1;
    }
    void disk(float active, float rate, float latency, int d = 0, float queue = 0) {
        s.value[idx(d, DiskMetric::Active)] = active; s.value[idx(d, DiskMetric::Read)] = rate; s.value[idx(d, DiskMetric::Queue)] = queue;
        s.value[idx(d, DiskMetric::Write)] = 0; s.value[idx(d, DiskMetric::Latency)] = latency;
    }
    const Diagnosis& run(int seconds) {
        for (int i = 0; i < seconds; ++i) { s.slot = ++t; h.push(t, 1, s.value); a.update(s, h); }
        return a.current();
    }
    bool on(Rule r) const { return a.active(r) != nullptr; }
};

// Die Netzkurve zeigt eine Minute in einem Maßstab: Mehr Durchsatz steht nie tiefer als weniger.
void netCurve() {
    auto v = std::make_unique<ViewData>();
    v->s.netCount = 1; v->s.net[0].linkDown = v->s.net[0].linkUp = 1000;
    v->limits.internetDownMbit = 250;
    float now[kMetricCount];
    for (float& x : now) x = kMissing;
    for (int t = 1; t <= 20; ++t) { now[idx(0, NetMetric::Down)] = t <= 10 ? 200.f : 400.f; v->h.push(t, 1, now); }
    const Reading r(*v, {.disk = -1, .net = 0});
    CHECK(r.netDown(0) > r.netDown(15) && std::abs(r.netDown(0) - 40) < 0.5f && std::abs(r.netDown(15) - 20) < 0.5f);
    // Nach der Spitze wieder 240 Mbit/s: Symbol und Kurve nennen dieselbe Auslastung.
    now[idx(0, NetMetric::Down)] = 240; v->h.push(21, 1, now);
    for (int i = 0; i < kMetricCount; ++i) v->s.value[i] = now[i];
    CHECK(std::abs(trayLoad(v->s, v->h, Resource::Net, v->limits) - Reading(*v, {.disk = -1, .net = 0}).netDown(0)) < 0.5f);
    // Eine Sekunde Spitze ändert den Maßstab nicht.
    now[idx(0, NetMetric::Down)] = 245;
    for (int t = 22; t <= 100; ++t) { now[idx(0, NetMetric::Down)] = t == 95 ? 320.f : 245.f; v->h.push(t, 1, now); }
    CHECK(netScale(v->h, v->limits, v->s, 0, NetMetric::Down) == 250);
    for (int t = 101; t <= 104; ++t) { now[idx(0, NetMetric::Down)] = 400; v->h.push(t, 1, now); }
    CHECK(netScale(v->h, v->limits, v->s, 0, NetMetric::Down) == 1000);
    // Was unter den festen Kopf gerollt ist, wird dort nicht getroffen.
    auto e = std::make_unique<Elements>();
    e->add(680, 16, 68, 32, act::kTenMinutes, L"10 min");
    e->add(428, 6, 312, 80, act::kInfo, L"Link")->under = 60;
    CHECK(e->hit(700, 20, true) == 0 && e->hit(700, 70, true) == 1 && e->hit(700, 70) == -1);
}

// Der Text für Fehlerberichte landet in öffentlichen Meldungen: kein VPN-Anbieter, kein Verbindungsname, nie zu lang.
void details() {
    auto s = std::make_unique<Snapshot>();
    s->clear();
    s->netCount = 2; s->diskCount = kMaxDisks;
    wcscpy_s(s->net[0].name, L"Zuhause"); wcscpy_s(s->net[0].device, L"Realtek");
    wcscpy_s(s->net[1].name, L"GeheimVPN"); wcscpy_s(s->net[1].device, L"GeheimVPN Tunnel"); s->net[1].tunnel = true;
    for (int i = 0; i < kMaxDisks; ++i) for (int k = 0; k < 63; ++k) s->disk[i].name[k] = L'x';
    wchar_t text[4096];
    const int n = systemDetails(text, *s, {});
    CHECK(n == static_cast<int>(wcslen(text)) && n < 4095);
    CHECK(!wcsstr(text, L"Geheim") && !wcsstr(text, L"Zuhause") && wcsstr(text, L": VPN") && wcsstr(text, L"Realtek"));
    CHECK(wcsstr(text, L"NVIDIA ") && wcsstr(text, L"Commit 92"));
}

void rules() {
    {   // Eine Karte mit 2 GB meldet etwas weniger und zählt trotzdem.
        auto b = std::make_unique<Bench>(); b->s.gpu.vramGb = 1.9; b->s.at(Metric::Gpu3D) = 60; b->s.at(Metric::GpuVram) = 97; b->s.at(Metric::GpuCopy) = 40; b->run(20);
        CHECK(b->on(Rule::VramFull));
    }
    {   // Viele volle Threads: die CPU bremst, nicht ein einzelner Kern. Bei zweien bleibt es beim Kern.
        for (const int full : {2, 9}) {
            auto b = std::make_unique<Bench>(); b->s.cpu.logical = 12;
            b->s.at(Metric::CpuMaxCore) = 97; b->s.at(Metric::CpuTotal) = 78; b->s.at(Metric::Gpu3D) = 30;
            float load[12];
            for (int k = 0; k < 12; ++k) load[k] = k < full ? 96.f : 20.f;
            for (int i = 0; i < 20; ++i) { b->h.pushCores(b->t + 1, 1, load, 12); b->run(1); }
            const Finding* f = b->a.active(Rule::CpuSingleCore);
            CHECK(f && f->cores == full);
        }
    }
    {   // Stromproblem vorbei, nur noch ein unklares Signal: Die Aussage zum Netzteil muss enden.
        auto b = std::make_unique<Bench>(); b->s.gpu.vendor = Avail::Ok; b->s.at(Metric::Gpu3D) = 90; b->s.at(Metric::GpuClock) = 2700; b->run(20);
        b->s.gpu.throttle = ThrottleSupply; b->run(10); CHECK(b->on(Rule::GpuHardware));
        b->s.gpu.throttle = ThrottleUnclear; b->run(20); CHECK(!b->on(Rule::GpuHardware) && !b->on(Rule::GpuUnclear));
        b->s.at(Metric::GpuClock) = 1500; b->run(200); CHECK(b->on(Rule::GpuUnclear) && !b->on(Rule::GpuHardware));
        b->s.at(Metric::GpuClock) = 2700; b->run(20); CHECK(!b->on(Rule::GpuUnclear));
    }
    { auto b = std::make_unique<Bench>(); CHECK(b->run(60).load == Load::Idle && b->a.current().active == 0); }
    {   // Rendern: volle GPU, kein Befund
        auto b = std::make_unique<Bench>(); b->run(30); b->s.at(Metric::Gpu3D) = 99; b->s.at(Metric::GpuVram) = 80;
        const Diagnosis& d = b->run(120);
        CHECK(d.load == Load::Gpu && d.active == 0);
    }
    {   // Volles VRAM ohne Transfers ist kein Engpass
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 98; b->s.at(Metric::GpuVram) = 98;
        CHECK(b->run(120).active == 0);
    }
    {   // Volles VRAM mit Transfers und einbrechender Last
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 98; b->run(60);
        b->s.at(Metric::GpuVram) = 98; b->s.at(Metric::GpuCopy) = 40; b->s.at(Metric::Gpu3D) = 60;
        b->run(4); CHECK(!b->on(Rule::VramFull));
        const Diagnosis& d = b->run(16);
        CHECK(d.finding.rule == Rule::VramFull && d.finding.severity == Severity::Warning && d.finding.evidence == Evidence::Suspected);
        CHECK(has(d.finding.before) && d.finding.before > 90 && d.finding.after < 65);
        b->s.at(Metric::GpuVram) = 93; b->s.at(Metric::GpuCopy) = 0; b->run(30); CHECK(b->on(Rule::VramFull));   // Hysterese hält
        b->s.at(Metric::GpuVram) = 80; b->run(8); CHECK(b->on(Rule::VramFull));
        b->run(5); CHECK(!b->on(Rule::VramFull));
    }
    {   // Eine voll rechnende GPU wartet nicht, auch wenn der Speicher voll ist und Daten wandern
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 99; b->s.at(Metric::GpuVram) = 96; b->s.at(Metric::GpuCopy) = 15;
        CHECK(b->run(120).active == 0 && b->a.current().load == Load::Gpu);
        b->s.at(Metric::Gpu3D) = 60; b->run(30); CHECK(b->on(Rule::VramFull));
        b->s.at(Metric::Gpu3D) = 99; b->run(25); CHECK(!b->on(Rule::VramFull));
    }
    {   // Voller Speicher allein hält den Befund nicht: Es müssen weiter Daten wandern
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 60; b->s.at(Metric::GpuVram) = 98; b->s.at(Metric::GpuCopy) = 40; b->run(20);
        b->s.at(Metric::GpuCopy) = 0; b->run(40); CHECK(b->on(Rule::VramFull));
        b->run(40); CHECK(!b->on(Rule::VramFull));
    }
    {   // Grafik im Prozessor: 512 MB eigener Speicher sind im Alltag voll
        auto b = std::make_unique<Bench>(); b->s.gpu.vramGb = 0.5; b->s.at(Metric::Gpu3D) = 20; b->s.at(Metric::GpuVram) = 97; b->run(70);
        b->s.at(Metric::GpuSharedGb) = 0.8f; CHECK(b->run(20).active == 0);
    }
    {   // Gemessener PCIe-Verkehr hebt den Beleggrad
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 60; b->s.at(Metric::GpuVram) = 98;
        b->s.gpu.pcieTheoretical = 31.5f; b->s.at(Metric::GpuPcieRx) = 20;
        CHECK(b->run(20).finding.evidence == Evidence::Likely);
    }
    {   // Ein voller Kern, wartende GPU: nur Vermutung
        auto b = std::make_unique<Bench>(); b->s.at(Metric::CpuMaxCore) = 100; b->s.at(Metric::Gpu3D) = 35;
        b->run(9); CHECK(!b->on(Rule::CpuSingleCore));
        const Diagnosis& d = b->run(10);
        CHECK(d.finding.rule == Rule::CpuSingleCore && d.finding.evidence == Evidence::Suspected);
    }
    {   // Ein voller Kern bei ruhender GPU ist einfach Arbeit
        auto b = std::make_unique<Bench>(); b->s.at(Metric::CpuMaxCore) = 100; CHECK(b->run(120).active == 0);
    }
    {   // Video ansehen oder aufnehmen und nebenbei rechnen ist kein Engpass
        auto b = std::make_unique<Bench>(); b->s.at(Metric::CpuMaxCore) = 100; b->s.at(Metric::Gpu3D) = 3; b->s.at(Metric::GpuDecode) = 20; CHECK(b->run(60).active == 0);
        b->s.at(Metric::GpuDecode) = 0; b->s.at(Metric::GpuEncode) = 60; CHECK(b->run(60).active == 0);
    }
    {   // Auch bei höherer Gesamtlast kann ein Kern bremsen, bei voller CPU nicht mehr
        auto b = std::make_unique<Bench>(); b->s.at(Metric::CpuMaxCore) = 100; b->s.at(Metric::CpuTotal) = 75; b->s.at(Metric::Gpu3D) = 40; b->run(20); CHECK(b->on(Rule::CpuSingleCore));
        b->s.at(Metric::CpuTotal) = 100; b->run(30); CHECK(b->a.current().active == 0 && b->a.current().load == Load::Cpu);
    }
    {   // Standby: Was vorher war, zählt nicht als Dauer
        auto b = std::make_unique<Bench>(); b->s.at(Metric::MemCommit) = 93; b->run(2); b->t += 8 * 3600;
        CHECK(b->run(1).active == 0);
        const int64_t woke = b->t;
        const Diagnosis& d = b->run(8);
        CHECK(d.finding.rule == Rule::MemoryPressure && d.finding.since == woke);
        b->t += 3600; CHECK(b->run(1).active == 0 && b->a.current().loadSince == b->t);
        b->s.at(Metric::MemCommit) = 40; b->s.at(Metric::CpuTotal) = 95; b->run(10); b->t += 3600; b->run(10);
        CHECK(b->a.current().load == Load::Cpu && b->t - b->a.current().loadSince < 10);
    }
    {   // Zwei langsame Laufwerke: Der Befund bleibt beim ersten, das zweite erbt dessen Dauer nicht
        auto b = std::make_unique<Bench>(); b->s.diskCount = 2; b->s.disk[1].ssd = true; b->s.disk[1].id = 2; b->disk(0, 0, 0, 1);
        b->disk(100, 12, 80); b->run(30); CHECK(b->a.current().finding.device == 0);
        const int64_t second = b->t; b->disk(100, 12, 80, 1); b->run(30); CHECK(b->a.current().finding.device == 0);
        b->disk(0, 0, 0); b->run(30);
        CHECK(b->a.current().finding.device == 1 && b->a.current().finding.since > second);
        auto next = std::make_unique<Snapshot>(b->s); next->diskCount = 1; next->disk[0] = b->s.disk[1]; next->disk[1] = {};
        const Moves m(b->s, *next); b->h.follow(m); b->a.follow(m); b->s = *next; b->disk(100, 12, 80); b->run(1);
        CHECK(b->a.current().finding.device == 0 && b->a.current().finding.since > second && b->a.current().finding.since < b->t - 10);
    }
    {   // Laufwerk antwortet nicht: beschäftigt, Aufträge warten, nichts wird fertig
        auto b = std::make_unique<Bench>(); b->disk(100, 0, 0, 0, 3); b->run(20); CHECK(b->on(Rule::DiskSlow));
        auto c = std::make_unique<Bench>(); c->disk(100, 0, 0, 0, 0); c->run(20); CHECK(!c->on(Rule::DiskSlow));  // ohne wartende Aufträge zählt der Zähler nur falsch
    }
    {   // Zweiter Befund bleibt sichtbar
        auto b = std::make_unique<Bench>(); b->s.disk[0].criticalWarning = 1; b->s.at(Metric::MemCommit) = 99;
        const Diagnosis& d = b->run(20);
        CHECK(d.finding.rule == Rule::DiskFailing && d.second.rule == Rule::MemoryExhausted && d.active >= 2);
    }
    {   // GPU bremst sich: Stromversorgung ist belegt und kritisch, ein unklarer Grund nur eine Warnung
        auto b = std::make_unique<Bench>(); b->s.gpu.vendor = Avail::Ok; b->s.at(Metric::Gpu3D) = 80; b->s.at(Metric::GpuClock) = 2700; b->run(20);
        b->s.gpu.throttle = ThrottleUnclear; CHECK(b->run(20).active == 0);  // ohne gesunkenen Takt nur Flackern
        b->s.at(Metric::GpuClock) = 1800; b->run(10); CHECK(b->a.current().finding.severity == Severity::Warning && b->a.current().finding.evidence == Evidence::Likely);
        b->s.gpu.throttle = ThrottleSupply; b->run(10); CHECK(b->a.current().finding.severity == Severity::Critical && b->a.current().finding.evidence == Evidence::Confirmed);
        CHECK(nvidiaThrottle(0x08 | 0x40) == ThrottleThermal && nvidiaThrottle(0x08 | 0x80) == ThrottleSupply && nvidiaThrottle(0x08) == ThrottleUnclear && nvidiaThrottle(0x04) == ThrottlePower);
    }
    {   // Rechner ohne lesbare GPU: Nach kurzer Zeit zählt der Rest wieder
        auto b = std::make_unique<Bench>(); b->s.gpu.engines = Avail::Failed; for (Metric m : {Metric::Gpu3D, Metric::GpuCompute, Metric::GpuEncode, Metric::GpuDecode}) b->s.at(m) = kMissing;
        CHECK(b->run(60).sensorLoss && b->a.current().lossSince == 1);
        b->s.gpu.engines = Avail::Pending; b->run(2); b->s.gpu.engines = Avail::Failed; b->s.at(Metric::CpuTotal) = 99;
        CHECK(!b->run(70).sensorLoss && b->a.current().load == Load::Cpu);
    }
    {   // Kurze Spitzen melden nichts
        auto b = std::make_unique<Bench>();
        for (int i = 0; i < 30; ++i) { b->s.at(Metric::CpuMaxCore) = i % 4 ? 20.f : 100.f; b->s.at(Metric::Gpu3D) = 40; b->run(1); }
        CHECK(b->a.current().active == 0);
    }
    {   // Laufwerk: schnell und voll beschäftigt ist gut, langsam und träge ist ein Engpass
        auto b = std::make_unique<Bench>(); b->disk(100, 3000, 1);
        CHECK(b->run(60).active == 0 && b->a.current().load == Load::Disk);
        b->disk(100, 12, 80); b->run(30);
        CHECK(b->on(Rule::DiskSlow) && b->a.current().finding.device == 0);
    }
    {   // Hohe Temperatur ohne bestätigte Drosselung: prüfen, nicht melden
        auto b = std::make_unique<Bench>(); b->s.at(Metric::GpuTemp) = 84; b->s.at(Metric::Gpu3D) = 99;
        const Diagnosis& d = b->run(60);
        CHECK(d.active == 0 && d.wantsGpuProof);
        b->s.gpu.vendor = Avail::Ok; b->s.at(Metric::GpuClock) = 2700; b->run(10);
        b->s.gpu.throttle = ThrottleThermal; b->s.at(Metric::GpuClock) = 2200; b->run(10);
        CHECK(d.finding.rule == Rule::GpuThermal && d.finding.evidence == Evidence::Confirmed && d.finding.before == 2700);
        b->s.gpu.throttle = ThrottlePower; b->run(40); CHECK(d.active == 0);  // Power-Limit unter Volllast ist normal
    }
    {   // Speicher
        auto b = std::make_unique<Bench>(); b->s.at(Metric::MemUsed) = 97; CHECK(b->run(60).active == 0);
        b->s.at(Metric::MemHardFaults) = 5000; CHECK(b->run(20).finding.rule == Rule::MemoryPressure);
        b->s.at(Metric::MemCommit) = 99;
        const Diagnosis& d = b->run(10);
        CHECK(d.finding.rule == Rule::MemoryExhausted && d.finding.severity == Severity::Critical && d.active == 2);
    }
    {   // Hohe Speicherzusage bei freiem RAM darf nicht als voller RAM gelten, auch wenn gerade geladen wird
        auto b = std::make_unique<Bench>(); b->s.at(Metric::MemUsed) = 60; b->s.at(Metric::MemCommit) = 93; b->s.at(Metric::MemHardFaults) = 3000;
        const Finding& f = b->run(20).finding;
        CHECK(f.rule == Rule::MemoryPressure && !f.ramFull && f.evidence == Evidence::Likely && f.value == 93);
        b->s.at(Metric::MemUsed) = 97; b->run(10);
        CHECK(f.ramFull && f.value == 97);
    }
    {   // Netz: volle Leitung ist produktiv, Internetbandbreite geht vor
        auto b = std::make_unique<Bench>(); b->s.value[idx(0, NetMetric::Down)] = 240;
        CHECK(b->run(20).load != Load::Net);
        Thresholds t; t.internetDownMbit = 250; b->a.configure(t);
        CHECK(b->run(20).load == Load::Net && b->a.current().active == 0);
        b->s.value[idx(0, NetMetric::Down)] = 700; CHECK(b->run(20).load == Load::Normal);  // schneller als das Internet: Heimnetz
        CHECK(netLimit(250, 1000, 240) == 250 && netLimit(250, 1000, 700) == 1000 && netLimit(0, 1000, 5) == 1000 && netLimit(250, 1000, kMissing) == 250);
        b->s.net[0].packetsPerSec = 80000; b->s.net[0].discardsPerSec = 50; CHECK(b->run(10).active == 0);  // unter einem Tausendstel
        b->s.net[0].packetsPerSec = 8000; CHECK(b->run(10).finding.rule == Rule::NetErrors && b->a.current().finding.evidence == Evidence::Likely);
        b->s.net[0].errorsPerSec = 50; CHECK(b->run(10).finding.evidence == Evidence::Confirmed);
    }
    {   // SMART-Warnung ist sofort kritisch; Ausfall eines Sensors wird gemeldet
        auto b = std::make_unique<Bench>(); b->s.disk[0].criticalWarning = 0x04;
        CHECK(b->run(1).finding.severity == Severity::Critical);
        b->s.gpu.engines = Avail::Failed; CHECK(b->run(1).sensorLoss);
    }
    {   // VRAM voll beim Rechnen statt beim Zeichnen: die stärkste Einheit zählt, nicht 3D
        auto b = std::make_unique<Bench>(); b->s.at(Metric::Gpu3D) = 0; b->s.at(Metric::GpuCompute) = 90; b->run(20);
        b->s.at(Metric::GpuVram) = 98; b->s.at(Metric::GpuCopy) = 60; b->s.at(Metric::GpuCompute) = 50; b->run(10);
        CHECK(b->on(Rule::VramFull));
    }
    {   // Fehlende Werte lösen nie etwas aus
        auto b = std::make_unique<Bench>(); b->s.clear(); b->s.diskCount = b->s.netCount = 0;
        CHECK(b->run(60).active == 0 && b->a.current().load == Load::Normal);
    }
}

void settings() {
    Settings s;
    CHECK(stepped(Step::InternetDown, 0, 1) == 5 && stepped(Step::InternetDown, 0, -1) == 0);
    CHECK(stepped(Step::InternetDown, 250, 1) == 300 && stepped(Step::InternetDown, 250, -1) == 200);
    CHECK(stepped(Step::InternetDown, 260, -1) == 250 && stepped(Step::InternetDown, 10000, 1) == 10000);
    CHECK(stepped(Step::Vram, 99, 1) == 99 && stepped(Step::GpuHot, 60, -1) == 60);
    stepValue(s, Step::GpuHot) = 75;
    CHECK(s.limits.gpuHotC == 75);
}

// Der Dienst darf den Treiber nur anfassen, solange jemand liest. Geprüft mit erfundener Quelle, ohne Adminrechte.
struct FakeSource final : TempSource {
    volatile LONG reads = 0, rests = 0;
    volatile TempState next = TempState::Ok;
    TempState read(float& c) override { InterlockedIncrement(&reads); c = 73.5f; return next; }
    void rest() override { InterlockedIncrement(&rests); }
};

void cpuTemperature() {
    CHECK(cpuTempFromRegister(0x4B800000u) == 75.5f);                 // 604 Achtelgrad
    CHECK(cpuTempFromRegister(0x4B880000u) == 26.5f && cpuTempFromRegister(0x4B830000u) == 26.5f);
    CHECK(cpuTempFromRegister(0x4B810000u) == 75.5f);
    CHECK(cpuTempOffset(L"AMD Ryzen 7 1700X Eight-Core Processor") == -20 && cpuTempOffset(L"AMD Ryzen 7 2700X Eight-Core Processor") == -10);
    CHECK(cpuTempOffset(L"AMD Ryzen Threadripper 2950X 16-Core Processor") == -27 && cpuTempOffset(L"AMD Ryzen 9 9950X 16-Core Processor") == 0);
    wchar_t other[] = L"--open", program[] = L"ShowMe.exe";
    wchar_t* arguments[] = {program, other};
    CHECK(cpuTempMain(1, arguments, 0) == -1 && cpuTempMain(2, arguments, 0) == -1);

    wchar_t name[64];
    swprintf_s(name, L"Local\\ShowMe.Test.%lu", GetCurrentProcessId());
    CpuTemperature reader(name);
    float v = kMissing;
    Avail state = Avail::Ok;
    CHECK(!reader.latest(v, state) && !has(v));                       // kein Dienst

    struct Run { Handle stop, mapping; TempShared* shared; FakeSource source; } run;
    run.stop = Handle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    run.mapping = Handle(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(TempShared), name));
    run.shared = static_cast<TempShared*>(MapViewOfFile(run.mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(TempShared)));
    const Handle thread(CreateThread(nullptr, 0, [](void* p) -> DWORD { Run& r = *static_cast<Run*>(p); cpuTempServe(r.stop.get(), r.mapping.get(), r.shared, r.source); return 0; }, &run, 0, nullptr));
    Sleep(1300);
    CHECK(run.source.reads == 0);                                     // niemand liest: der Treiber bleibt unberührt
    CHECK(reader.latest(v, state) && state == Avail::Pending && !has(v));
    Sleep(2000);
    CHECK(reader.latest(v, state) && state == Avail::Ok && v == 73.5f && run.source.reads > 0);
    run.source.next = TempState::NoDriver;
    Sleep(1300);
    v = kMissing;
    CHECK(reader.latest(v, state) && state == Avail::NoDriver && !has(v));
    reader.release();
    Sleep(1800);
    const LONG after = run.source.reads;
    CHECK(run.source.rests > 0);                                      // Treiber wieder losgelassen
    Sleep(1800);
    CHECK(run.source.reads == after);
    SetEvent(run.stop.get());
    CHECK(WaitForSingleObject(thread.get(), 2000) == WAIT_OBJECT_0);
    run.source.next = TempState::Ok;
    run.shared->state = TempState::Ok; run.shared->celsius = 900; run.shared->stampMs = static_cast<LONG64>(GetTickCount64());
    v = kMissing;
    CHECK(reader.latest(v, state) && state == Avail::Failed && !has(v));  // unmögliche Zahl wird nicht gezeigt
    run.shared->celsius = 50; run.shared->version = kTempVersion + 1;
    CHECK(reader.latest(v, state) && state == Avail::Failed && !has(v));  // anderer Stand des Dienstes
    UnmapViewOfFile(run.shared);
}

// Welche Ressource zeigt das Tray-Icon?
void trayChoice() {
    Snapshot s; s.clear(); s.diskCount = s.netCount = 0;
    Diagnosis d; d.load = Load::Normal;
    Dominant pick;
    const auto h = std::make_unique<History>();
    Thresholds limits;
    auto at = [&](int64_t slot) { s.slot = slot; return (h->push(slot, 1, s.value), pick.update(s, *h, d, limits)); };
    s.at(Metric::CpuTotal) = 40; s.at(Metric::Gpu3D) = 45;
    for (int i = 0; i < 10; ++i) CHECK(at(i) == Resource::Cpu);       // fünf Punkte Vorsprung reichen nicht
    s.at(Metric::Gpu3D) = 90;
    CHECK(at(10) == Resource::Cpu && at(12) == Resource::Cpu && at(13) == Resource::Gpu);
    s.at(Metric::MemUsed) = 85; s.at(Metric::Gpu3D) = 20;             // belegter Speicher allein bestimmt nichts
    for (int i = 14; i < 20; ++i) CHECK(at(i) != Resource::Ram);
    d.finding.severity = Severity::Warning; d.finding.rule = Rule::MemoryPressure;
    CHECK(at(20) == Resource::Ram);                                   // ein Befund gilt sofort
    d.finding.severity = Severity::None; d.load = Load::Idle;
    CHECK(at(21) == Resource::Cpu);
    s.netCount = 1; s.net[0].linkDown = s.net[0].linkUp = 1000;        // die Internetbandbreite geht vor
    s.value[idx(0, NetMetric::Down)] = 95; s.value[idx(0, NetMetric::Up)] = 1;
    CHECK(trayLoad(s, *h, Resource::Net, limits) < 10);
    limits.internetDownMbit = 100;
    CHECK(trayLoad(s, *h, Resource::Net, limits) == 95);
}

// Das Bild muss in jeder Größe und jedem Zustand innerhalb der Fläche liegen und bei mehr Last voller werden.
void trayPictures() {
    TrayPicture p;
    for (int n : {16, 20, 24, 28, 32, 40, 48, 64}) for (int r = 0; r < kResources; ++r) {
        auto filled = [&](float v, TrayState state) {
            p.draw(n, static_cast<Resource>(r), v, state, kDark);
            int count = 0;
            for (int i = 0; i < n * n; ++i) count += p.pixel[i] != 0;
            return count;
        };
        const int empty = filled(0, TrayState::Normal), half = filled(50, TrayState::Normal), full = filled(100, TrayState::Normal);
        CHECK(empty > 0 && half > empty && full > half && full < n * n);
        CHECK(filled(kMissing, TrayState::Missing) > 0 && filled(100, TrayState::Critical) > 0);
    }
}

} // namespace

// Einrichten des Dienstes: die eigene EXE festhalten und kopieren; dazu der Autostart nach dem Verschieben
void setup() {
    wchar_t self[MAX_PATH], moved[MAX_PATH + 8], copy[MAX_PATH + 8];
    {
        const Handle held = holdOwnExe(self);
        CHECK(static_cast<bool>(held));
        swprintf_s(moved, L"%s.weg", self);
        swprintf_s(copy, L"%s.kopie", self);
        DeleteFileW(copy);
        CHECK(!MoveFileExW(self, moved, 0) && GetLastError() == ERROR_SHARING_VIOLATION);
        CHECK(copyExactly(held.get(), copy) == NO_ERROR);
        CHECK(copyExactly(held.get(), copy) == ERROR_FILE_EXISTS);  // eine fremde Datei am Ziel wird nicht benutzt
        WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
        CHECK(GetFileAttributesExW(self, GetFileExInfoStandard, &a) && GetFileAttributesExW(copy, GetFileExInfoStandard, &b) && a.nFileSizeLow == b.nFileSizeLow);
        CHECK(DeleteFileW(copy));
    }
    CHECK(MoveFileExW(self, moved, 0) && MoveFileExW(moved, self, 0));
    wchar_t command[MAX_PATH + 8];
    swprintf_s(command, L"\"%s\"", self);
    CHECK(!autostartTargetGone(command) && autostartTargetGone(L"\"C:\\gibt es nicht\\ShowMe.exe\"") && !autostartTargetGone(L"\"\\\\gibt-es-nicht\\x\\ShowMe.exe\"") && !autostartTargetGone(L"") && !autostartTargetGone(L"\"C:\\a.exe\" --open"));
}

int main() {
    settings();
    cpuTemperature();
    trayChoice();
    trayPictures();
    formats();
    history();
    moving();
    setup();
    netCurve();
    details();
    rules();
    printf("%d Pruefungen, %d Fehler\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
