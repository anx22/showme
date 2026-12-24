// Quick View: der Rechner als Schaltbild. Links steigen die Daten vom Laufwerk über RAM und PCIe in den
// VRAM, rechts stehen die Einheiten, die damit rechnen.
#include "ui/view.h"
#include <algorithm>
#include <iterator>

namespace showme {

namespace {

constexpr float kTop = 16, kRow = 100, kStory = 410;
constexpr int kColumns = 30, kStep = 2;
constexpr float kPitch = 140.f / 30;
constexpr wchar_t kNb[] = L"\u00a0";

struct Cell { Resource r; int row; bool right; };
constexpr Cell kCells[] = {{Resource::Vram, 0, false}, {Resource::Gpu, 0, true}, {Resource::Pcie, 1, false},
                           {Resource::Ram, 2, false}, {Resource::Cpu, 2, true}, {Resource::Disk, 3, false}, {Resource::Net, 3, true}};

// Nebenangabe unter dem Namen für den Moment `age`
Text subline(const Reading& r, Resource res, int age, bool known) {
    Text t;
    if (!known) return t.add(res == Resource::Pcie && r.v.s.gpu.vendor == Avail::Pending ? tr(L"wird gemessen", L"measuring") : tr(L"kein Messwert", L"no reading"));
    const Snapshot& s = r.v.s;
    auto pair = [&](double a, double b, int decimalsB, const wchar_t* unit) {
        return t.number(a, 1).add(kNb).add(L"/").add(kNb).number(b, decimalsB).add(kNb).add(unit);
    };
    switch (res) {
        case Resource::Cpu: return t.add(tr(L"Kern max. ", L"Core max. ")).percent(r.value(Metric::CpuMaxCore, age)).add(percentSign());
        case Resource::Ram: return pair(r.value(Metric::MemUsedGb, age), s.mem.totalGb, s.mem.totalGb >= 100 ? 0 : 1, L"GB");
        case Resource::Vram: return pair(r.value(Metric::GpuVramGb, age), s.gpu.vramGb, 1, L"GB");
        case Resource::Gpu: {
            const float w = r.value(Metric::GpuPower, age);
            if (!has(w)) return has(r.value(Metric::GpuTemp, age)) ? t.number(r.value(Metric::GpuTemp, age), 0).add(kNb).add(L"°C") : t;
            t.number(w, 0);
            if (has(s.gpu.powerLimitW)) t.add(kNb).add(L"/").add(kNb).number(s.gpu.powerLimitW, 0);
            return t.add(kNb).add(L"W");
        }
        case Resource::Pcie: return s.gpu.pcieGen ? t.number(s.gpu.pcieGen, 0).add(L".0").add(kNb).add(L"×").add(kNb).number(s.gpu.pcieWidth, 0) : t;
        case Resource::Disk: return formatRate(r.disk(DiskMetric::Read, age) + r.disk(DiskMetric::Write, age));
        case Resource::Net: return formatNet(std::max(r.net(NetMetric::Down, age), r.net(NetMetric::Up, age)));
        default: return t;
    }
}

void spoken(Element& e, const Reading& r, Resource res, float v, const Text& sub, const Story& story) {
    if (!has(v)) { e.value.add(tr(L"kein Messwert", L"no reading")); return; }
    e.value.percent(v).add(tr(L" Prozent", L" percent"));
    if (sub.size()) e.value.add(L", ").add(sub.c_str());
    if (story.cause == res) e.value.add(story.severity == Severity::Critical ? tr(L", kritisch", L", critical") : tr(L", Ursache des Engpasses", L", cause of the bottleneck"));
    (void)r;
}

} // namespace

int hoverColumn(const ViewState& s, const Elements& e) {
    const int hit = e.hit(s.mouseX, s.mouseY);
    if (s.page != Page::Quick || hit < 0 || e.item[hit].id >= act::kOpen + kResources) return -1;
    const Element& q = e.item[hit];
    const float left = q.x < 100 ? 20.f : 320.f;
    if (s.mouseX < left || s.mouseX >= left + 140 || s.mouseY < q.y + 45 || s.mouseY >= q.y + 82) return -1;
    return kColumns - 1 - static_cast<int>((s.mouseX - left) / kPitch);
}

void Painter::quick(const Reading& r) {
    const ViewData& v = r.v;
    Story story = describe(r);
    if (state.welcome && story.severity == Severity::None) story = welcome();
    const bool critical = story.severity == Severity::Critical;
    const Color alarm = critical ? t.crit : t.warnFill;
    const int column = state.column;
    // Unter dem Zeiger zeigen die Werte den Moment der Säule.
    const int back = std::max(column, 0);
    const int age = column < 0 || v.h.newest() < 0 ? 0 : static_cast<int>(std::max<int64_t>(0, v.h.newest() - ((v.h.newest() / kStep - back) * kStep + kStep - 1)));

    for (const Cell& q : kCells) {
        const float y = kTop + kRow * static_cast<float>(q.row), x = q.right ? 320.f : 20.f, edge = q.right ? 240.f : 0.f;
        const int id = act::kOpen + static_cast<int>(q.r);
        Text name;
        name.add(resourceName(q.r));
        if (q.r == Resource::Disk && r.diskInfo() && r.diskInfo()->letters[0]) name.add(L" ").add(diskLabel(*r.diskInfo()).c_str());
        const float now = column < 0 ? r.load(q.r) : columnMax(v.h, kStep, back, [&](int a) { return r.load(q.r, a); });
        const bool known = has(now), cause = story.cause == q.r;
        const bool causeNow = cause && age <= story.causeAge;
        const Text sub = subline(r, q.r, age, known);
        if (Element* el = element(edge, y - 12, 240, 100, id, name.c_str())) spoken(*el, r, q.r, now, sub, story);
        if (state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == id) c.fill(edge, y - 12, 240, 100, t.well);

        const Color data = dataColor(t, q.r);
        c.resourceIcon(q.r, q.right ? 260.f : 176.f, y, 44, causeNow ? alarm : data, known, t);
        percentValue(x + 140, y + 19, now, causeNow, critical);
        const float room = 140 - 8 - (c.firstPass() ? 0 : c.textWidth(L"100", Style::Value) + 14);
        c.text(x, y + 13, name.c_str(), Style::Name, t.ink, Align::Left, now >= 99.5f ? room : room + 14);
        c.text(x, y + 36, sub.c_str(), Style::Small, t.sec, Align::Left, 140);

        const bool store = q.r == Resource::Ram || q.r == Resource::Vram;
        if (!store) {
            columns(x + kPitch / 2, y + 45 + 6.5f * kPitch, kColumns, 7, kPitch, kPitch, 1.75f, data,
                    [&](int k) { return columnMax(v.h, kStep, k, [&](int a) { return r.load(q.r, a); }); });
        } else {
            // Linie über 60 s; seit Beginn des Engpasses in der Farbe des Befunds
            Point part[61];
            int n = 0;
            auto flush = [&](Color color, float w) { if (n > 1) c.polyline(part, n, w, color); n = 0; };
            for (int a = 60; a >= 0; --a) {
                const float p = r.load(q.r, a);
                if (!has(p)) { flush(cause && a < story.causeAge ? alarm : data, 1.25f); continue; }
                const Point at{x + 137 - 137.f * static_cast<float>(a) / 60, y + 45 + 16 * (1 - p / 100)};
                part[n++] = at;
                if (cause && a == story.causeAge) { flush(data, 1.25f); part[n++] = at; }
            }
            flush(cause ? alarm : data, cause ? 1.5f : 1.25f);
            const float last = r.load(q.r);
            const float ly = y + 45 + 16 * (1 - (has(last) ? last : 0) / 100);
            if (has(last)) { c.disc(x + 137, ly, 3.25f, t.bg); c.disc(x + 137, ly, 2.5f, cause ? alarm : data); }
            else {
                // Die Lücke läuft auf der letzten bekannten Höhe weiter.
                int gap = 0;
                while (gap <= 60 && !has(r.load(q.r, gap))) ++gap;
                const float level = gap <= 60 ? y + 45 + 16 * (1 - r.load(q.r, gap) / 100) : y + 53;
                c.line(x + 137 - 137.f * static_cast<float>(std::min(gap, 60)) / 60, level, x + 137, level, 1, t.trace2, {7, 4});
            }

            const double total = q.r == Resource::Ram ? v.s.mem.totalGb : v.s.gpu.vramGb;
            if (total > 0) {
                const int unit = cellUnit(total, 32);
                const int count = std::max(1, static_cast<int>(std::ceil(total / unit - 0.02)));
                const float limit = q.r == Resource::Vram ? v.limits.vramPercent : 95;
                const float part2 = has(now) ? now / 100 * static_cast<float>(count) : 0;
                cells(x, y + 67, 140, 9, count, part2, data, known);
                const float mark = x + 140 * limit / 100;
                if (causeNow && known && now > limit) c.rect(mark, y + 67, 140 * (now - limit) / 100, 9, alarm);
                c.rect(mark - 1, y + 64, 3, 15, t.bg);
                c.rect(mark, y + 64, 1, 15, t.ink);
            }
        }
        if (story.affected == q.r && !store && story.causeAge >= 0 && story.causeAge < kColumns * kStep) {
            const float mark = x + kPitch * static_cast<float>(kColumns - story.causeAge / kStep);
            c.line(mark, y + 42, mark, y + 79, 1, alarm);
        }
        if (column >= 0) c.rect(x + kPitch * static_cast<float>(kColumns - 1 - column), y + 42, kPitch, 38, t.ink, 0, 0.07f);
    }

    // --- Leitungen -----------------------------------------------------------------------------
    const Point up1[] = {{193, 215}, {193, 165}}, up2[] = {{193, 111}, {193, 65}}, down1[] = {{203, 65}, {203, 111}}, down2[] = {{203, 165}, {203, 215}};
    link(up1, 2, r.pcieToCard(age));
    link(up2, 2, r.pcieToCard(age));
    link(down1, 2, r.pcieBack(age));
    link(down2, 2, r.pcieBack(age));
    const Point read[] = {{185, 311}, {185, 260}}, write[] = {{194, 260}, {194, 311}};
    link(read, 2, r.diskRead(age));
    link(write, 2, r.diskWrite(age));
    const Point down[] = {{277, 311}, {277, 295}, {271, 289}, {209, 289}, {203, 283}, {203, 260}};
    const Point up[] = {{212, 260}, {212, 277}, {215, 280}, {275, 280}, {286, 291}, {286, 311}};
    link(down, static_cast<int>(std::size(down)), r.netDown(age));
    link(up, static_cast<int>(std::size(up)), r.netUp(age));
    noMeasure(223, 38, 257);
    noMeasure(223, 238, 257);

    // --- PCIe je Richtung ----------------------------------------------------------------------
    {
        const float y = kTop + kRow;
        const GpuInfo& g = v.s.gpu;
        auto rate = [](float x) { Text s; s.number(x, 1); return has(x) ? s.add(kNb).add(L"GB/s") : s; };
        if (g.vendor == Avail::Unsupported) {
            c.text(260, y + 13, tr(L"Durchsatz nur mit NVIDIA-Treiber", L"Throughput needs the"), Style::Small, t.sec, Align::Left, 200);
            c.text(260, y + 30, tr(L"messbar", L"NVIDIA driver"), Style::Small, t.sec);
        } else {
            c.text(260, y + 13, tr(L"Zur Karte", L"To the card"), Style::Small, t.ink);
            c.text(460, y + 13, rate(r.value(Metric::GpuPcieRx, age)).c_str(), Style::Small, t.ink, Align::Right);
            bar(260, y + 19, 200, 5, r.pcieToCard(age), t.io);
            if (has(g.pciePeak) && g.pcieTheoretical > 0) {
                const float mark = 260 + 199 * std::min(1.f, g.pciePeak / g.pcieTheoretical);
                c.rect(mark - 1, y + 16, 3, 11, t.bg);
                c.rect(mark, y + 16, 1, 11, t.ink);
            }
            c.text(260, y + 42, tr(L"Zurück", L"Back"), Style::Small, t.ink);
            c.text(460, y + 42, rate(r.value(Metric::GpuPcieTx, age)).c_str(), Style::Small, t.ink, Align::Right);
            bar(260, y + 48, 200, 5, r.pcieBack(age), t.io);
            Text limit;
            if (g.pcieGen) limit.add(tr(L"Grenze je Richtung", L"Limit per direction"));
            else limit.add(g.vendor == Avail::Failed ? tr(L"NVIDIA-Treiber antwortet nicht", L"NVIDIA driver not responding") : tr(L"NVIDIA-Werte werden geladen", L"Loading NVIDIA readings"));
            c.text(260, y + 74, limit.c_str(), Style::Small, t.sec);
            if (g.pcieGen) c.text(460, y + 74, rate(g.pcieTheoretical).c_str(), Style::Small, t.sec, Align::Right);
        }
    }

    // --- Diagnose ------------------------------------------------------------------------------
    c.fill(0, kStory, kQuickSize.w, kQuickSize.h - kStory, t.well);
    Text hint;
    if (column < 0) hint.add(tr(L"1 Säule = 2", L"1 column = 2")).add(kNb).add(L"s"); else hint = formatAgo(back * kStep);
    const float hintWidth = c.firstPass() ? 0 : c.textWidth(hint.c_str(), Style::Small);
    c.text(20, 438, story.title.c_str(), Style::Title, critical ? t.crit : t.ink, Align::Left, 440 - 12 - hintWidth);
    say(20, 420, 300, 24, tr(L"Diagnose", L"Diagnosis"), story.title.c_str());
    c.text(460, 438, hint.c_str(), Style::Small, t.sec, Align::Right);
    for (int i = 0; i < 3; ++i) {
        const Story::Line& l = story.line[i];
        const float y = 452 + 25 * static_cast<float>(i);
        if (!l.text.size()) continue;
        c.icon(l.icon, 20, y, 18, 1, l.cause ? alarm : t.ink);
        c.text(48, y + 13.5f, l.text.c_str(), Style::Body, t.ink, Align::Left, i < 2 ? 412.f : kLastLine);
        say(20, y, 380, 20, l.text.c_str());
    }
    element(436, 498, 32, 32, act::kSettings, tr(L"Einstellungen", L"Settings"));
    c.icon(Icon::Controller, 442, 504, 18, 1, state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == act::kSettings ? t.ink : t.sec);
}

} // namespace showme
