// Detail View: eine Ressource von innen. Alle fünf Seiten teilen Kopf, Innenschema, Verläufe, Einheiten,
// Prozesse, Grenzen und Diagnose; sie unterscheiden sich nur in den Daten.
#include "ui/view.h"
#include <algorithm>
#include <iterator>

namespace showme {

namespace {

constexpr wchar_t kNb[] = L"\u00a0";
constexpr float kHead = 60, kFoot = 72;
constexpr int kMaxThreadRows = 16;

Text percentText(float v) { Text t; t.percent(v); return has(v) ? t.add(percentSign()) : t; }
Text withUnit(double v, int decimals, const wchar_t* unit) { Text t; t.number(v, decimals); return has(static_cast<float>(v)) ? t.add(kNb).add(unit) : t; }
Text ofLimit(float v, float limit, const wchar_t* unit) {
    Text t;
    t.number(v, 0);
    if (!has(v)) return t;
    if (has(limit) && limit > 0) t.add(kNb).add(L"/").add(kNb).number(limit, 0);
    return t.add(kNb).add(unit);
}

int threadRows(const Snapshot& s) { return std::clamp(s.cpu.logical, 1, kMaxThreadRows); }
int unitRows(const Reading& r, Resource res) {
    switch (res) {
        case Resource::Cpu: return threadRows(r.v.s);
        case Resource::Ram: return 4;
        case Resource::Disk: return std::max(1, r.v.s.diskCount);
        case Resource::Net: return std::max(1, r.v.s.netCount);
        default: return 6;
    }
}
int limitRows(Resource res) { return res == Resource::Gpu || res == Resource::Ram ? 2 : 3; }
float unitsEnd(const Reading& r, Resource res) { return 386 + 19 * static_cast<float>(unitRows(r, res) - 1) + 10; }
int processRows(const Reading& r, Resource res) {
    if (res == Resource::Net) return 2;
    const float spare = unitsEnd(r, res) - (460 + 25 * static_cast<float>(limitRows(res)));
    return std::clamp(3 + static_cast<int>(spare / 24), 3, kTopRows);
}

Resource pageOf(Resource r) { return r == Resource::Vram || r == Resource::Pcie ? Resource::Gpu : r; }

const wchar_t* shortName(const Finding& f) {
    switch (f.rule) {
        case Rule::VramFull: return tr(L"VRAM voll", L"VRAM full");
        case Rule::GpuThermal: return tr(L"zu heiß", L"too hot");
        case Rule::GpuHardware: return tr(L"Stromversorgung", L"power supply");
        case Rule::GpuUnclear: return tr(L"Takt gesenkt", L"clock lowered");
        case Rule::CpuLimited: return tr(L"gebremst", L"held back");
        case Rule::MemoryPressure: case Rule::MemoryExhausted: return tr(L"RAM knapp", L"RAM low");
        case Rule::DiskSlow: return tr(L"überlastet", L"overloaded");
        case Rule::CpuSingleCore: return f.cores > 2 ? tr(L"CPU voll", L"CPU full") : tr(L"ein Kern voll", L"one core full");
        case Rule::NetErrors: return tr(L"Paketfehler", L"Packet errors");
        default: return tr(L"Befund", L"finding");
    }
}

// Alles, was die Teile einer Seite gemeinsam brauchen
struct Sheet {
    Painter& p;
    Canvas& c;
    const Theme& t;
    const Reading& r;
    const Snapshot& s;
    const Resource res;
    const Story story;
    const Color data, alarm;
    const int second;   // Sekunden je Säule im Hauptverlauf

    void label(float x, float y, const wchar_t* text, Style st, Color col, Align a = Align::Left, float max = 0) { c.text(x, y, text, st, col, a, max); }

    // --- Innenschema ---------------------------------------------------------------------------
    void node(float x, Resource icon, const wchar_t* name, float v, const Text& sub, bool cause, const wchar_t* missing = tr(L"kein Messwert", L"no reading")) {
        c.resourceIcon(icon, x, 82, 56, cause ? alarm : dataColor(t, icon), has(v), t);
        nodeText(x, name, v, sub, cause, missing);
    }
    void node(float x, Icon icon, const wchar_t* name, float v, const Text& sub, const wchar_t* missing) {
        c.icon(icon, x + 4, 86, 48, 1.25f, has(v) ? t.ink : t.trace2);
        nodeText(x, name, v, sub, false, missing);
    }
    void nodeText(float x, const wchar_t* name, float v, const Text& sub, bool cause, const wchar_t* missing) {
        label(x, 163, name, Style::Name, t.ink, Align::Left, 62);
        label(x + 106, 164, percentText(v).c_str(), cause ? Style::NodeCause : Style::Node, cause ? (story.severity == Severity::Critical ? t.crit : t.warnText) : has(v) ? t.ink : t.sec, Align::Right);
        label(x, 180, has(v) ? sub.c_str() : missing, Style::Small, t.sec, Align::Left, 124);
        Text spoken = percentText(v);
        p.say(x, 82, 124, 100, name, (has(v) ? spoken.add(L", ").add(sub.c_str()) : spoken = Text{}.add(missing)).c_str());
    }
    void both(float x, float forward, float back) {
        const Point a[] = {{x, 105}, {x + 130, 105}}, b[] = {{x + 130, 115}, {x, 115}};
        p.link(a, 2, forward);
        p.link(b, 2, back);
    }
    void fact(int row, const wchar_t* name, const Text& value) {
        const float y = 100 + 25 * static_cast<float>(row);
        label(428, y, name, Style::Body, t.ink);
        label(740, y, value.c_str(), Style::Body, t.ink, Align::Right);
        p.say(428, y - 14, 312, 20, name, value.c_str());
    }

    // --- Verläufe ------------------------------------------------------------------------------
    template <class F> float bin(int step, int back, F&& at) const { return columnMax(r.v.h, step, back, at); }
    template <class F> float highest(F&& at) const {
        float m = kMissing;
        for (int a = 0; a < 60 * second; ++a) { const float v = at(a); if (has(v) && (!has(m) || v > m)) m = v; }
        return m;
    }
    void title(float x, float right, const wchar_t* name, const wchar_t* scale) {
        const float w = c.firstPass() ? 0 : c.textWidth(scale, Style::Small) + 8;
        label(x, 226, name, Style::BodyBold, t.ink, Align::Left, right - x - w);
        label(right, 226, scale, Style::Small, t.sec, Align::Right);
    }
    void timeAxis() {
        const Finding& f = r.v.d.finding;
        const bool mine = f.severity != Severity::None && (pageOf(story.cause) == res || story.affected == res) && story.causeAge >= 0 && story.causeAge < 60 * second;
        float from = 1000, to = 0;
        if (mine) {
            const float x = 20 + 5 * (60 - static_cast<float>(story.causeAge / second));
            c.line(x, 232, x, 313, 1, alarm);
            Text m;
            m.add(shortName(f)).add(L", −").add(formatDuration(story.causeAge).c_str());
            const float half = c.firstPass() ? 0 : c.textWidth(m.c_str(), Style::Small) / 2, mid = std::clamp(x, 20 + half, 320 - half);
            from = mid - half - 6; to = mid + half + 6;
            label(mid, 327, m.c_str(), Style::Small, story.severity == Severity::Critical ? t.crit : t.warnText, Align::Center);
        }
        const wchar_t* start = second == 1 ? L"−60 s" : L"−10 min";
        if (from > 20 + 48) label(20, 327, start, Style::Small, t.sec);
        if (to < 320 - 26) label(320, 327, tr(L"jetzt", L"now"), Style::Small, t.sec, Align::Right);
    }
    int hovered() const {
        const float x = p.state.mouseX, y = p.state.mouseY - p.dy;
        return x < 20 || x >= 320 || y < 232 || y >= 312 ? -1 : 59 - static_cast<int>((x - 20) / 5);
    }
    Text range() const { Text n; return n.add(second == 1 ? L", 60 s" : L", 10 min"); }

    template <class F> void mainField(const wchar_t* name, Color color, F&& at) {
        const int h = hovered();
        Text head, scale;
        head.add(name).add(range().c_str());
        if (h >= 0) scale.add(formatAgo(h * second).c_str()).add(L": ").add(percentText(bin(second, h, at)).c_str());
        else scale.add(L"100").add(percentSign());
        title(20, 320, head.c_str(), scale.c_str());
        p.columns(22.5f, 306.5f, 60, 15, 5, 5, 1.9f, color, [&](int k) { return bin(second, k, at); });
        if (h >= 0) c.rect(20 + 5 * static_cast<float>(59 - h), 232, 5, 80, t.ink, 0, 0.07f);
        timeAxis();
    }

    // Zwei Richtungen im selben Maßstab, gespiegelt an der Mitte
    template <class F, class G> void mirrored(float x, int n, float step, int rowsUp, int rowsDown, float base, float radius, int binSeconds, float top, F&& up, G&& down) {
        const Color second2 = t.trace2;
        auto percent = [&](float v) { return !has(v) ? kMissing : top > 0 ? std::min(100.f, 100 * v / top) : 0.f; };
        p.columns(x + step / 2, base, n, rowsUp, step, step, radius, t.io, [&](int k) { return percent(bin(binSeconds, k, up)); });
        for (int k = 0; k < n; ++k) {
            const float v = percent(bin(binSeconds, n - 1 - k, down));
            for (int row = 0; row < rowsDown; ++row)
                // Gleicher Maßstab: eine Zeile bedeutet unten so viel wie oben.
                p.columnDot(x + step / 2 + static_cast<float>(k) * step, base + 1.638f * step + static_cast<float>(row) * step, has(v) ? v : 0, row, rowsUp, radius, second2);
        }
    }
    template <class F, class G> void mainMirrored(const wchar_t* name, const wchar_t* unit, F&& up, G&& down) {
        const float top = std::max(has(highest(up)) ? highest(up) : 0, has(highest(down)) ? highest(down) : 0);
        const int h = hovered();
        Text head, scale;
        head.add(name).add(range().c_str());
        auto rate = [&](float v) { return wcscmp(unit, L"net") == 0 ? formatNet(v) : formatRate(v); };
        if (h >= 0) scale.add(formatAgo(h * second).c_str()).add(L": ").add(rate(bin(second, h, up)).c_str()).add(L", ").add(rate(bin(second, h, down)).c_str());
        else scale.add(L"max. ").add(rate(top).c_str());
        title(20, 320, head.c_str(), scale.c_str());
        mirrored(20, 60, 5, 8, 7, 269.5f, 1.9f, second, top, up, down);
        if (h >= 0) c.rect(20 + 5 * static_cast<float>(59 - h), 232, 5, 80, t.ink, 0, 0.07f);
        timeAxis();
    }
    // Kleiner Verlauf; `top` = Wert der vollen Höhe
    template <class F> void smallField(float x, float right, int n, const wchar_t* name, const Text& scale, const wchar_t* foot, Color color, float top, F&& at) {
        const float step = (right - x) / static_cast<float>(n);
        title(x, right, name, scale.c_str());
        const int rows = static_cast<int>(78 / step);
        p.columns(x + step / 2, 309 - step / 2, n, rows, step, step, std::min(2.2f, step * 0.38f), color, [&](int k) {
            const float v = bin(60 * second / n, k, at);
            return !has(v) ? kMissing : top > 0 ? std::min(100.f, 100 * v / top) : 0.f;
        });
        label(x, 327, foot, Style::Small, t.sec, Align::Left, right - x);
    }

    // --- Belegung aus 100 Punkten -----------------------------------------------------------------
    struct Share { Text name; double gb; Color color; };
    void allocation(const wchar_t* name, double total, const Share* share, int n) {
        title(352, 520, name, formatGb(total).c_str());
        const bool known = total > 0 && has(static_cast<float>(total));
        int dots = 0;
        double sum = 0;
        for (int i = 0; i < n; ++i) {
            sum += known && share[i].gb > 0 ? share[i].gb : 0;
            const int until = known ? std::clamp(static_cast<int>(std::lround(100 * sum / total)), 0, 100) : 0;
            for (; dots < until; ++dots) c.dot(356 + 8.4f * static_cast<float>(dots / 5), 271.6f - 8.4f * static_cast<float>(dots % 5), 3.2f, share[i].color);
            const float y = 293 + 17 * static_cast<float>(i);
            c.dot(356, y - 4, 3.2f, share[i].color);
            const Text gb = formatGb(share[i].gb);
            label(367, y, share[i].name.c_str(), Style::Small, t.ink, Align::Left, 90);
            label(520, y, gb.c_str(), Style::Small, t.ink, Align::Right);
        }
        for (; dots < 100; ++dots) c.dot(356 + 8.4f * static_cast<float>(dots / 5), 271.6f - 8.4f * static_cast<float>(dots % 5), 1.2f, t.ghostDot);
    }
    void byProcess(const wchar_t* name, double total, float used, ProcessScanner::By by, double (*of)(const ProcessRow&)) {
        Share share[3]{};
        const int k = static_cast<int>(by);
        double rest = has(used) ? used : 0;
        const Color colors[] = {t.memory, t.memory2, t.trace2};
        int n = 0;
        for (int i = 0; i < std::min(2, r.v.topCount[k]) && has(used); ++i) {
            const double gb = std::min(rest, of(r.v.top[k][i]));
            if (gb < 0.05) break;
            share[n] = {plainName(r.v.top[k][i].name), gb, colors[n]};
            rest -= gb;
            ++n;
        }
        share[n].name.add(n ? tr(L"Übrige", L"Other") : tr(L"Belegt", L"Used"));
        share[n].gb = has(used) ? rest : kMissing;
        share[n].color = n ? t.trace2 : t.memory;
        allocation(name, total, share, n + 1);
    }

    // --- Einheiten ------------------------------------------------------------------------------
    template <class F> void unit(int row, const wchar_t* name, const Text& value, int id, bool selected, F&& at) {
        const float y = 386 + 19 * static_cast<float>(row);
        if (id >= 0) {
            if (Element* e = p.element(12, y - 14, 316, 19, id, name)) { e->value = value; e->selected = selected; }
            if (p.state.hover >= 0 && p.state.hover < p.e.count && p.e.item[p.state.hover].id == id) c.fill(12, y - 14, 316, 19, t.well);
        }
        label(20, y, name, selected ? Style::Small : Style::Small, id >= 0 && !selected ? t.sec : t.ink, Align::Left, 72);
        label(320, y, value.c_str(), Style::Small, t.ink, Align::Right);
        if (id < 0) p.say(20, y - 14, 300, 19, name, value.c_str());
        float v[30];
        for (int k = 0; k < 30; ++k) v[k] = at(29 - k);
        p.levels(98, y - 4, 30, 6, data, v);
    }
    void unitsHead(const wchar_t* name, const wchar_t* scale = nullptr) {
        label(20, 366, name, Style::BodyBold, t.ink);
        label(320, 366, scale ? scale : second == 1 ? tr(L"1 Punkt = 2 s", L"1 dot = 2 s") : tr(L"1 Punkt = 20 s", L"1 dot = 20 s"), Style::Small, t.sec, Align::Right);
    }
    void metricUnit(int row, const wchar_t* name, Metric m) {
        unit(row, name, percentText(r.value(m)), -1, false, [&](int k) { return bin(2 * second, k, [&](int a) { return r.value(m, a); }); });
    }

    // --- Prozesse -------------------------------------------------------------------------------
    template <class A, class B> void processes(int rows, ProcessScanner::By by, const wchar_t* first, const wchar_t* secondName, A&& a, B&& b, double cellTotal) {
        const int k = static_cast<int>(by);
        const int unitGb = cellTotal > 0 ? cellUnit(cellTotal, 16) : 0;
        label(352, 366, tr(L"Prozesse", L"Processes"), Style::BodyBold, t.ink);
        label(530, 366, first, Style::Small, t.sec, Align::Right);
        Text head;
        head.add(secondName);
        if (unitGb) head.add(tr(L", 1 Zelle = ", L", 1 cell = ")).number(unitGb, 0).add(kNb).add(L"GB");
        if (unitGb) label(556, 366, head.c_str(), Style::Small, t.sec); else label(740, 366, head.c_str(), Style::Small, t.sec, Align::Right);
        if (!r.v.topCount[k]) label(374, 392, r.v.rates ? tr(L"Keine nennenswerte Last", L"No notable load") : tr(L"Werden ermittelt", L"Being collected"), Style::Body, t.sec);
        for (int i = 0; i < std::min(rows, r.v.topCount[k]); ++i) {
            const ProcessRow& q = r.v.top[k][i];
            const float y = 392 + 24 * static_cast<float>(i);
            const Style st = i ? Style::Body : Style::BodyBold;
            c.icon(Icon::Proc, 352, y - 12, 15, 1, t.sec);
            Text name = plainName(q.name);
            if (q.instances > 1) name.add(L" (").number(q.instances, 0).add(L")");
            const Text value = a(q);
            label(374, y, name.c_str(), st, t.ink, Align::Left, 530 - 10 - c.textWidth(value.c_str(), Style::Body) - 374);
            label(530, y, value.c_str(), Style::Body, t.ink, Align::Right);
            if (unitGb) {
                const double gb = by == ProcessScanner::By::Memory ? q.memGb : q.vramGb;
                for (int g = 0; g < 16 && g * unitGb < gb; ++g)
                    c.rect(556 + 7.5f * static_cast<float>(g), y - 9, 5.9f * std::min(1.f, static_cast<float>(gb / unitGb) - static_cast<float>(g)), 9, t.memory, 2);
            }
            label(740, y, b(q).c_str(), st, t.ink, Align::Right);
            Text spoken;
            p.say(352, y - 14, 388, 20, name.c_str(), spoken.add(first).add(L" ").add(value.c_str()).add(L", ").add(secondName).add(L" ").add(b(q).c_str()).c_str());
        }
    }

    // --- Grenzen --------------------------------------------------------------------------------
    void limit(int rows, int row, Icon icon, const wchar_t* name, const Text& value, float percent, bool unavailable = false) {
        const float y = 473 + 24 * static_cast<float>(rows - 3) + 25 * static_cast<float>(row);
        c.icon(icon, 351, y - 13, 17, 1, unavailable ? t.sec : t.ink);
        label(374, y, name, Style::Body, unavailable ? t.sec : t.ink);
        label(740, y, value.c_str(), unavailable ? Style::Small : Style::Body, unavailable ? t.sec : t.ink, Align::Right);
        p.say(351, y - 14, 389, 22, name, value.c_str());
        if (!has(percent)) return;
        c.rect(556, y - 8, 96, 7, t.ghost, 3);
        if (percent > 0) c.rect(556, y - 8, 0.96f * std::min(percent, 100.f), 7, t.io, 3);
        c.rect(651, y - 11, 1.5f, 13, t.ink);
    }

    void gpu();
    void cpu();
    void ram();
    void disk();
    void net();
};

Text because(Avail a) {
    Text t;
    switch (a) {
        case Avail::Off: return t.add(tr(L"In den Einstellungen ausgeschaltet", L"Switched off in the settings"));
        case Avail::NoDriver: return t.add(tr(L"Ohne Kernel-Treiber nicht messbar", L"Needs a kernel driver"));
        case Avail::Pending: case Avail::OnDemand: return t.add(tr(L"Wird geladen", L"Loading"));
        case Avail::Failed: return t.add(tr(L"Kein Messwert", L"No reading"));
        default: return t.add(tr(L"Vom Gerät nicht geliefert", L"Not provided by the device"));
    }
}

void Sheet::gpu() {
    const GpuInfo& g = s.gpu;
    const Metric unit3 = r.gpuUnit();
    const wchar_t* unitName = unit3 == Metric::GpuCompute ? L"Compute" : L"3D";
    Text sub;
    const float rx = r.value(Metric::GpuPcieRx), tx = r.value(Metric::GpuPcieTx);
    node(24, Resource::Pcie, L"PCIe", r.load(Resource::Pcie), withUnit(has(rx) && has(tx) ? std::max(rx, tx) : kMissing, 1, L"GB/s"), false,
         g.vendor == Avail::Unsupported ? tr(L"nur mit NVIDIA-Treiber", L"needs NVIDIA driver") : g.vendor == Avail::Pending ? tr(L"wird gemessen", L"measuring") : tr(L"kein Messwert", L"no reading"));
    node(226, Icon::Copy, L"Copy", r.value(Metric::GpuCopy), sub.add(tr(L"Kopiereinheit", L"Copy engine")), tr(L"kein Messwert", L"no reading"));
    const float usedGb = r.value(Metric::GpuVramGb);
    node(428, Resource::Vram, L"VRAM", r.load(Resource::Vram), withUnit(has(usedGb) ? std::max(0.0, g.vramGb - usedGb) : kMissing, 1, tr(L"GB frei", L"GB free")), story.cause == Resource::Vram);
    Text last;
    const Finding& f = r.v.d.finding;
    if (f.rule == Rule::VramFull && f.severity != Severity::None && has(f.before)) last.add(tr(L"vorher ", L"was ")).add(percentText(f.before).c_str());
    else last = withUnit(r.value(Metric::GpuClock), 0, L"MHz");
    node(630, Resource::Gpu, unitName, r.value(unit3), has(r.value(Metric::GpuClock)) || last.size() > 1 ? last : Text{}, story.cause == Resource::Gpu);
    both(88, r.pcieToCard(0), r.pcieBack(0));
    both(290, r.value(Metric::GpuCopy), r.value(Metric::GpuCopy));
    const Point toUnit[] = {{492, 110}, {622, 110}};
    p.link(toUnit, 2, has(r.value(Metric::GpuMemCtl)) ? r.value(Metric::GpuMemCtl) : r.value(unit3));

    mainField(unitName, t.compute, [&](int a) { return r.value(unit3, a); });
    byProcess(tr(L"VRAM-Belegung", L"VRAM usage"), g.vramGb, usedGb, ProcessScanner::By::Vram, [](const ProcessRow& q) { return static_cast<double>(q.vramGb); });
    if (g.vendor == Avail::Unsupported) {
        title(552, 740, L"PCIe", L"");
        label(552, 246, tr(L"Durchsatz nur mit NVIDIA-", L"Throughput can only be read"), Style::Small, t.sec);
        label(552, 262, tr(L"Treiber messbar", L"with the NVIDIA driver"), Style::Small, t.sec);
    } else {
        Text peak;
        if (has(g.pciePeak)) peak.add(L"max. ").add(withUnit(g.pciePeak, 1, L"GB/s").c_str());
        title(552, 740, L"PCIe", peak.c_str());
        // Prozent der jeweils ausgehandelten Verbindung, denn sie wechselt mit der Last zwischen den Stufen.
        mirrored(552, 30, 6.267f, 8, 4, 281, 2.2f, 2 * second, 100, [&](int a) { return r.pcieToCard(a); }, [&](int a) { return r.pcieBack(a); });
        if (has(g.pciePeak) && g.pcieTheoretical > 0 && g.pciePeak <= g.pcieTheoretical) {
            const float y = 284.1f - 50.1f * g.pciePeak / g.pcieTheoretical;
            c.line(552, y, 740, y, 1, t.sec);
        }
        label(552, 327, tr(L"oben zur Karte, unten zurück", L"top to the card, bottom back"), Style::Small, t.sec);
    }

    unitsHead(tr(L"Einheiten", L"Engines"));
    if (g.computeSeparate || g.engines != Avail::Ok) metricUnit(0, L"Compute", Metric::GpuCompute);
    else {
        label(20, 386, L"Compute", Style::Small, t.sec);
        label(320, 386, tr(L"vom Treiber unter 3D geführt", L"driver counts it as 3D"), Style::Small, t.sec, Align::Right);
    }
    metricUnit(1, L"3D", Metric::Gpu3D);
    metricUnit(2, L"Copy", Metric::GpuCopy);
    metricUnit(3, L"Encode", Metric::GpuEncode);
    metricUnit(4, L"Decode", Metric::GpuDecode);
    metricUnit(5, L"Controller", Metric::GpuMemCtl);

    const int rows = processRows(r, res);
    processes(rows, story.cause == Resource::Vram ? ProcessScanner::By::Vram : ProcessScanner::By::Gpu, L"GPU", L"VRAM", [](const ProcessRow& q) { return percentText(q.gpu); },
              [](const ProcessRow& q) { return formatGb(q.vramGb); }, g.vramGb);
    const float w = r.value(Metric::GpuPower), temp = r.value(Metric::GpuTemp);
    limit(rows, 0, Icon::Power, tr(L"Leistung", L"Power"), has(w) ? ofLimit(w, g.powerLimitW, L"W") : because(g.vendor), has(w) && g.powerLimitW > 0 ? 100 * w / g.powerLimitW : kMissing, !has(w));
    limit(rows, 1, Icon::Temp, tr(L"Temperatur", L"Temperature"), has(temp) ? ofLimit(temp, g.tempLimitC, L"°C") : because(g.vendor), has(temp) && g.tempLimitC > 0 ? 100 * temp / g.tempLimitC : kMissing, !has(temp));
}

void Sheet::cpu() {
    const CpuInfo& q = s.cpu;
    int best = 0;
    for (int i = 1; i < q.logical; ++i) if (q.core[i] > q.core[best]) best = i;
    Text ramSub, coreSub;
    ramSub.add(formatGb(s.mem.availableGb).c_str()).add(tr(L" frei", L" free"));
    node(24, Resource::Ram, L"RAM", r.load(Resource::Ram), ramSub, story.cause == Resource::Ram);
    node(327, Resource::Cpu, tr(L"Kern", L"Core"), r.value(Metric::CpuMaxCore), coreSub.add(tr(L"höchster, Thread ", L"highest, thread ")).number(best, 0), story.cause == Resource::Cpu && r.v.d.finding.rule == Rule::CpuSingleCore && r.v.d.finding.cores < 3);
    node(630, Resource::Cpu, tr(L"Gesamt", L"Total"), r.value(Metric::CpuTotal), withUnit(q.logical, 0, L"Threads"), story.cause == Resource::Cpu && (r.v.d.finding.rule == Rule::CpuLimited || r.v.d.finding.cores > 2));
    p.noMeasure(92, 110, 317);
    p.noMeasure(395, 110, 620);

    mainField(tr(L"Gesamtlast", L"Total load"), t.compute, [&](int a) { return r.value(Metric::CpuTotal, a); });
    smallField(352, 520, 30, tr(L"Stärkster Kern", L"Busiest core"), percentText(100), second == 1 ? tr(L"letzte 60 s", L"last 60 s") : tr(L"letzte 10 min", L"last 10 min"), t.compute, 100, [&](int a) { return r.value(Metric::CpuMaxCore, a); });
    auto effective = [&](int a) { return r.value(Metric::CpuEffective, a); };
    const float top = std::max(static_cast<float>(q.baseMhz), has(highest(effective)) ? highest(effective) : 0);
    Text scale, foot;
    scale.add(L"max. ").add(withUnit(top, 0, L"MHz").c_str());
    foot.add(withUnit(r.value(Metric::CpuEffective), 0, L"MHz").c_str()).add(tr(L", aktiv ", L", active ")).add(withUnit(r.value(Metric::CpuClock), 0, L"MHz").c_str());
    if (q.clock == Avail::Ok || q.clock == Avail::Pending) smallField(552, 740, 30, tr(L"Effektiver Takt", L"Effective clock"), scale, foot.c_str(), t.compute, top, effective);
    else { title(552, 740, tr(L"Effektiver Takt", L"Effective clock"), L""); label(552, 246, because(q.clock).c_str(), Style::Small, t.sec); }

    unitsHead(L"Threads", second == 1 ? nullptr : tr(L"letzte 60 s, 1 Punkt = 2 s", L"last 60 s, 1 dot = 2 s"));
    const int rows = threadRows(s);
    for (int i = 0; i < rows; ++i) {
        const int from = i * q.logical / rows, to = std::max(from + 1, (i + 1) * q.logical / rows);
        auto at = [&](int a) { float m = kMissing; for (int k = from; k < to; ++k) { const float v = r.v.h.core(k, a); if (has(v) && (!has(m) || v > m)) m = v; } return m; };
        Text name;
        name.add(L"Thread ").number(from, 0);
        if (to - from > 1) name.add(L"–").number(to - 1, 0);
        unit(i, name.c_str(), percentText(at(0)), -1, false, [&](int k) { return columnMax(r.v.h, 2, k, at); });
    }

    const int n = processRows(r, res);
    processes(n, ProcessScanner::By::Cpu, L"CPU", L"RAM", [](const ProcessRow& x) { return percentText(x.cpu); }, [](const ProcessRow& x) { return formatGb(x.memGb); }, 0);
    const float w = r.value(Metric::CpuPower), lim = r.value(Metric::CpuLimit);
    limit(n, 0, Icon::Power, tr(L"Leistung", L"Power"), has(w) ? withUnit(w, 0, L"W") : because(q.power), kMissing, !has(w));
    const float temp = r.value(Metric::CpuTemp);
    limit(n, 1, Icon::Temp, tr(L"Temperatur", L"Temperature"), has(temp) ? withUnit(temp, 0, L"°C") : q.temperature == Avail::Unsupported ? Text{}.add(tr(L"Nur mit AMD Ryzen messbar", L"Only available with AMD Ryzen")) : because(q.temperature), kMissing, !has(temp));
    Text throttle;
    if (!has(lim)) throttle = because(q.clock); else if (lim >= 99.5f) throttle.add(tr(L"keine", L"none")); else throttle.add(tr(L"auf ", L"limited to ")).add(percentText(lim).c_str()).add(tr(L" begrenzt", L""));
    limit(n, 2, Icon::Clock, tr(L"Drosselung", L"Throttling"), throttle, kMissing, !has(lim));
}

void Sheet::ram() {
    const MemInfo& m = s.mem;
    const float in = r.value(Metric::MemHardFaults), out = r.value(Metric::MemPageOut);
    Text page, freeText;
    page.add(tr(L"lädt ", L"reads ")).number(in, 0).add(tr(L" Seiten/s", L" pages/s"));
    int system = -1;
    for (int d = 0; m.pageDrive && d < s.diskCount && system < 0; ++d) if (wcschr(s.disk[d].letters, m.pageDrive)) system = d;
    node(24, Resource::Disk, L"Paging", system < 0 ? kMissing : r.v.h.at(idx(system, DiskMetric::Active), 0), page, false);
    node(327, Resource::Ram, L"RAM", r.load(Resource::Ram), freeText.add(formatGb(m.availableGb).c_str()).add(tr(L" frei", L" free")), story.cause == Resource::Ram);
    Text cores;
    node(630, Resource::Cpu, L"CPU", r.value(Metric::CpuTotal), cores.add(tr(L"Kern max. ", L"Core max. ")).add(percentText(r.value(Metric::CpuMaxCore)).c_str()), story.cause == Resource::Cpu);
    const Point toRam[] = {{88, 105}, {317, 105}}, toDisk[] = {{317, 115}, {88, 115}};
    p.link(toRam, 2, in);
    p.link(toDisk, 2, out);
    p.noMeasure(395, 110, 620);

    mainField(L"Commit", t.memory, [&](int a) { return r.value(Metric::MemCommit, a); });
    byProcess(tr(L"RAM-Belegung", L"RAM usage"), m.totalGb, r.value(Metric::MemUsedGb), ProcessScanner::By::Memory, [](const ProcessRow& q) { return static_cast<double>(q.memGb); });
    auto faults = [&](int a) { return r.value(Metric::MemHardFaults, a); };
    const float top = highest(faults);
    Text scale;
    scale.add(L"max. ").number(top, 0).add(L"/s");
    smallField(552, 740, 30, L"Hard Faults", scale, tr(L"Seiten je Sekunde vom Laufwerk", L"pages per second from the drive"), t.io, top, faults);

    unitsHead(tr(L"Verlauf", L"History"));
    metricUnit(0, tr(L"Belegt", L"Used"), Metric::MemUsed);
    metricUnit(1, L"Commit", Metric::MemCommit);
    auto rate = [&](int row, const wchar_t* name, Metric x) {
        const float most = highest([&](int a) { return r.value(x, a); });
        Text now;
        now.number(r.value(x), 0).add(L"/s");
        unit(row, name, now, -1, false, [&](int k) { const float v = bin(2 * second, k, [&](int a) { return r.value(x, a); }); return !has(v) ? kMissing : most > 0 ? 100 * v / most : 0; });
    };
    rate(2, tr(L"Nachgeladen", L"Paged in"), Metric::MemHardFaults);
    rate(3, tr(L"Ausgelagert", L"Paged out"), Metric::MemPageOut);

    const int n = processRows(r, res);
    processes(n, ProcessScanner::By::Memory, L"CPU", L"RAM", [](const ProcessRow& x) { return percentText(x.cpu); }, [](const ProcessRow& x) { return formatGb(x.memGb); }, m.totalGb);
    Text commit;
    commit = ofLimit(static_cast<float>(m.commitGb), static_cast<float>(m.commitLimitGb), L"GB");
    limit(n, 0, Icon::Ram, tr(L"Verfügbar", L"Available"), formatGb(m.availableGb), kMissing);
    limit(n, 1, Icon::Controller, tr(L"Commit-Limit", L"Commit limit"), commit, r.value(Metric::MemCommit));
}

void Sheet::disk() {
    const DiskInfo* d = r.diskInfo();
    if (!d) { label(20, 226, tr(L"Kein Laufwerk gefunden", L"No drive found"), Style::BodyBold, t.ink); return; }
    Text name, ramSub;
    name.add(diskLabel(*d).c_str());
    const float read = r.disk(DiskMetric::Read), write = r.disk(DiskMetric::Write);
    node(24, Resource::Disk, name.c_str(), r.disk(DiskMetric::Active), formatRate(read + write), story.cause == Resource::Disk);
    node(226, Resource::Ram, L"RAM", r.load(Resource::Ram), ramSub.add(formatGb(s.mem.availableGb).c_str()).add(tr(L" frei", L" free")), story.cause == Resource::Ram);
    both(88, r.diskRead(0), r.diskWrite(0));
    Text link, peak, health;
    if (has(d->theoreticalMBs)) link.add(formatRate(d->theoreticalMBs).c_str()); else link.add(tr(L"nicht gemeldet", L"not reported"));
    fact(0, tr(L"Verbindung, theoretisch", L"Link, theoretical"), link);
    fact(1, tr(L"Höchster Durchsatz bisher", L"Highest throughput so far"), peak.add(formatRate(d->peakReadMBs).c_str()).add(L" / ").add(formatRate(d->peakWriteMBs).c_str()));
    if (has(d->wearPercent)) health.add(tr(L"Verschleiß ", L"Wear ")).add(percentText(d->wearPercent).c_str()).add(tr(L", Reserve ", L", spare ")).add(percentText(d->sparePercent).c_str()); else health.add(d->ssd ? tr(L"vom Laufwerk nicht geliefert", L"not provided by the drive") : tr(L"nur bei SSDs abgefragt", L"only read from SSDs"));
    fact(2, tr(L"Zustand", L"Health"), health);

    mainMirrored(tr(L"Lesen und Schreiben", L"Read and write"), L"disk", [&](int a) { return r.disk(DiskMetric::Read, a); }, [&](int a) { return r.disk(DiskMetric::Write, a); });
    const bool space = d->freeGb >= 0 && d->sizeGb > 0;
    Share share[2]{};
    share[0].name.add(tr(L"Belegt", L"Used")); share[0].gb = space ? d->sizeGb - d->freeGb : kMissing; share[0].color = t.io;
    allocation(tr(L"Speicherplatz", L"Space"), d->sizeGb, share, 1);
    label(367, 310, tr(L"Frei", L"Free"), Style::Small, t.ink);
    label(520, 310, formatGb(space ? d->freeGb : kMissing).c_str(), Style::Small, t.ink, Align::Right);
    c.dot(356, 306, 1.2f, t.ghostDot);
    auto latency = [&](int a) { return r.disk(DiskMetric::Latency, a); };
    const float top = highest(latency);
    Text scale, foot;
    scale.add(L"max. ").add(withUnit(top, 1, L"ms").c_str());
    foot.add(tr(L"Dauer je Zugriff, jetzt ", L"Time per access, now ")).add(withUnit(latency(0), 1, L"ms").c_str());
    smallField(552, 740, 30, tr(L"Latenz", L"Latency"), scale, foot.c_str(), t.io, top, latency);

    unitsHead(tr(L"Laufwerke, aktive Zeit", L"Drives, active time"));
    for (int i = 0; i < s.diskCount; ++i) {
        const Text id = diskLabel(s.disk[i]);
        unit(i, id.c_str(), percentText(r.v.h.at(idx(i, DiskMetric::Active), 0)), act::kDisk + i, i == r.f.disk, [&](int k) { return bin(2 * second, k, [&](int a) { return r.v.h.at(idx(i, DiskMetric::Active), a); }); });
    }
    const int n = processRows(r, res);
    processes(n, ProcessScanner::By::Io, tr(L"Lesen", L"Read"), tr(L"Schreiben", L"Write"), [](const ProcessRow& x) { return formatRate(x.ioRead); }, [](const ProcessRow& x) { return formatRate(x.ioWrite); }, 0);
    Text queue;
    queue.number(r.disk(DiskMetric::Queue), 1).add(tr(L" bei ", L" at ")).number(r.disk(DiskMetric::Iops), 0).add(L" IOPS");
    limit(n, 0, Icon::Disk, tr(L"Warteschlange", L"Queue"), queue, kMissing);
    const float hot = has(d->tempCritC) ? d->tempCritC : d->tempWarnC;
    limit(n, 1, Icon::Temp, tr(L"Temperatur", L"Temperature"), has(d->tempC) ? ofLimit(d->tempC, hot, L"°C") : because(d->health), has(d->tempC) && has(hot) ? 100 * d->tempC / hot : kMissing, !has(d->tempC));
    const float now = std::max(read, write), best = std::max(has(d->peakReadMBs) ? d->peakReadMBs : 0, has(d->peakWriteMBs) ? d->peakWriteMBs : 0);
    limit(n, 2, Icon::Clock, tr(L"Vom Höchstwert", L"Share of peak"), percentText(best > 0 ? 100 * now / best : kMissing), has(now) && best > 0 ? 100 * now / best : kMissing);
}

void Sheet::net() {
    const NetInfo* q = r.netInfo();
    if (!q) { label(20, 226, tr(L"Kein Netzwerkadapter verbunden", L"No network adapter connected"), Style::BodyBold, t.ink); return; }
    const float down = r.net(NetMetric::Down), up = r.net(NetMetric::Up), errors = r.net(NetMetric::Errors);
    Text ramSub, link, own, peak;
    node(24, Resource::Net, tr(L"Netz", L"Network"), r.load(Resource::Net), formatNet(has(down) && has(up) ? std::max(down, up) : kMissing), story.cause == Resource::Net);
    node(226, Resource::Ram, L"RAM", r.load(Resource::Ram), ramSub.add(formatGb(s.mem.availableGb).c_str()).add(tr(L" frei", L" free")), story.cause == Resource::Ram);
    both(88, r.netDown(0), r.netUp(0));
    link.add(formatNet(q->linkDown).c_str());
    fact(0, tr(L"Verbindung, ausgehandelt", L"Link, negotiated"), link);
    fact(1, tr(L"Höchster Durchsatz bisher", L"Highest throughput so far"), peak.add(formatNet(q->peakDown).c_str()).add(L" / ").add(formatNet(q->peakUp).c_str()));
    const Thresholds& set = r.v.limits;
    // Ist nur eine Richtung eingestellt, gilt für die andere die Verbindung.
    auto direction = [](float mbit) { return mbit > 0 ? formatNet(mbit) : Text{}.add(L"–"); };
    if (set.internetDownMbit > 0 || set.internetUpMbit > 0) own.add(direction(set.internetDownMbit).c_str()).add(L" / ").add(direction(set.internetUpMbit).c_str()); else own.add(tr(L"nicht eingestellt", L"not set"));
    fact(2, tr(L"Internetbandbreite", L"Internet bandwidth"), own);

    mainMirrored(tr(L"Laden und Senden", L"Download and upload"), L"net", [&](int a) { return r.net(NetMetric::Down, a); }, [&](int a) { return r.net(NetMetric::Up, a); });
    auto bad = [&](int a) { return r.net(NetMetric::Errors, a); };
    const float top = highest(bad);
    Text scale;
    if (top > 0) scale.add(L"max. ").number(top, 0).add(L"/s"); else scale.add(has(top) ? tr(L"keine", L"none") : L"–");
    smallField(352, 740, 60, tr(L"Fehler und verworfene Pakete", L"Errors and dropped packets"), scale, tr(L"je Sekunde, Fehler und Verwerfungen zusammen", L"per second, errors and drops combined"), t.io, top, bad);

    unitsHead(L"Adapter");
    for (int i = 0; i < s.netCount; ++i) {
        const NetInfo& a = s.net[i];
        auto load = [&](int age) {
            const float x = r.v.h.at(idx(i, NetMetric::Down), age), y = r.v.h.at(idx(i, NetMetric::Up), age);
            if (!has(x) || !has(y)) return kMissing;
            return static_cast<float>(std::min(100.0, 100 * std::max(a.linkDown > 0 ? x / a.linkDown : 0, a.linkUp > 0 ? y / a.linkUp : 0)));
        };
        unit(i, a.name, percentText(load(0)), act::kNet + i, i == r.f.net, [&](int k) { return bin(2 * second, k, load); });
    }
    label(352, 366, tr(L"Prozesse", L"Processes"), Style::BodyBold, t.ink);
    label(352, 392, tr(L"Windows gibt den Netzverkehr je Prozess nur mit Administrator-", L"Windows shares network traffic per process only with admin"), Style::Small, t.sec);
    label(352, 408, tr(L"rechten heraus. Show Me läuft ohne.", L"rights. Show Me runs without them."), Style::Small, t.sec);
    const int n = processRows(r, res);
    limit(n, 0, Icon::Net, tr(L"Laden", L"Download"), percentText(r.netDown(0)), r.netDown(0));
    limit(n, 1, Icon::Net, tr(L"Senden", L"Upload"), percentText(r.netUp(0)), r.netUp(0));
    Text e;
    e.number(errors, 0);
    if (has(errors)) e.add(tr(L" je Sekunde", L" per second"));
    limit(n, 2, Icon::Warn, tr(L"Paketfehler", L"Packet errors"), e, kMissing);
}

} // namespace

Size detailSize(const Reading& r, Resource resource) {
    const Resource res = pageOf(resource);
    const float right = 473 + 24 * static_cast<float>(processRows(r, res) - 3) + 25 * static_cast<float>(limitRows(res) - 1) + 10;
    return {760, std::max(592.f, std::max(unitsEnd(r, res), right) + 12 + kFoot)};
}

void Painter::detail(const Reading& r) {
    const Resource res = pageOf(state.resource);
    const Story story = describe(r);
    const Size size = detailSize(r, res);
    const float height = static_cast<float>(c.height()) / c.scale();
    state.scroll = std::clamp(state.scroll, 0.f, std::max(0.f, size.h - height));

    // Kopf
    if (Element* e2 = element(10, 14, 32, 32, act::kBack, tr(L"Zurück zur Übersicht", L"Back to overview"))) (void)e2;
    if (state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == act::kBack) c.fill(10, 14, 32, 32, t.well);
    c.icon(Icon::Back, 16, 20, 20, 1.25f, t.ink);
    c.resourceIcon(res, 46, 14, 32, dataColor(t, res), true, t);
    Text title, device;
    title.add(resourceName(res));
    switch (res) {
        case Resource::Gpu: device.add(r.v.s.gpu.name); break;
        case Resource::Cpu: device.add(r.v.s.cpu.name); break;
        case Resource::Ram: device.add(formatGb(r.v.s.mem.totalGb).c_str()).add(tr(L" nutzbar", L" usable")); break;
        case Resource::Disk: if (const DiskInfo* d = r.diskInfo()) { title.add(L" ").add(diskLabel(*d).c_str()); device.add(d->name); } break;
        default: if (const NetInfo* n = r.netInfo()) { title.add(L", ").add(n->name); device.add(n->device); } break;
    }
    c.text(92, 27, title.c_str(), Style::Head, t.ink, Align::Left, 440);
    c.text(92, 44, device.c_str(), Style::Small, t.sec, Align::Left, 440);
    const struct { float right; const wchar_t* name; int id; bool on; } tabs[] = {{660, L"60 s", act::kMinute, !state.tenMinutes}, {740, L"10 min", act::kTenMinutes, state.tenMinutes}};
    for (const auto& q : tabs) {
        if (Element* el = element(q.right - 60, 16, 68, 32, q.id, q.name)) el->selected = q.on;
        c.text(q.right, 34, q.name, q.on ? Style::BodyBold : Style::Body, q.on ? t.ink : t.sec, Align::Right);
        const float w = c.firstPass() ? 0 : c.textWidth(q.name, Style::BodyBold);
        if (q.on) c.rect(q.right - w, 41, w, 1.5f, t.ink);
    }

    dy = -state.scroll;
    under = kHead;
    c.scrollBegin(dy, kHead, height);
    Sheet sheet{*this, c, t, r, r.v.s, res, story, dataColor(t, res), story.severity == Severity::Critical ? t.crit : t.warnFill, state.tenMinutes ? 10 : 1};
    c.rect(20, 204, 720, 1, t.hair);
    c.rect(20, 342, 720, 1, t.hair);
    switch (res) {
        case Resource::Cpu: sheet.cpu(); break;
        case Resource::Ram: sheet.ram(); break;
        case Resource::Disk: sheet.disk(); break;
        case Resource::Net: sheet.net(); break;
        default: sheet.gpu(); break;
    }
    // Diagnose
    const float foot = std::max(size.h, height) - kFoot;
    c.fill(0, foot, 760, kFoot, t.well);
    const bool found = story.severity != Severity::None;
    c.icon(found || r.v.d.sensorLoss ? Icon::Warn : story.line[0].icon, 20, foot + 14, 22, 1.25f, found ? sheet.alarm : t.ink);
    c.text(54, foot + 30, story.title.c_str(), Style::Title, story.severity == Severity::Critical ? t.crit : t.ink, Align::Left, 686);
    c.text(54, foot + 52, story.sentence.c_str(), Style::Body, t.ink, Align::Left, 686);
    say(20, foot + 10, 720, 50, story.title.c_str(), story.sentence.c_str());
    c.scrollEnd();
    dy = under = 0;
    // Passt die Seite nicht ganz ins Bild, zeigt ein schmaler Balken, wo man ist.
    if (size.h > height + 1) {
        const float track = height - kHead - 8, thumb = std::max(24.f, track * height / size.h);
        c.rect(753, kHead + 4 + (track - thumb) * state.scroll / (size.h - height), 3, thumb, t.trace2, 1.5f);
    }
}

} // namespace showme
