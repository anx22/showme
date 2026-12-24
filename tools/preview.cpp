// Zeichnet die Fenster ohne Oberfläche in BMP-Dateien.
//   showme_preview <Ordner> [Prozent] [Namensteil]   erfundene Beispielwerte, zum Abgleich mit dem Entwurf
//   showme_preview --en ...                          dasselbe mit englischer Oberfläche
//   showme_preview --texts                           prüft, ob alle Befundtexte in ihre Zeilen passen
//   showme_preview --layout                          sucht auf allen Seiten nach gekürzten und überlappenden Texten
//   showme_preview --live <Ordner> [Prozent]         misst 65 Sekunden auf diesem Rechner und zeichnet diese Werte in beiden Sprachen
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "sensors/nvidia.h"
#include "sensors/sampler.h"
#include "ui/tray_icon.h"
#include "ui/view.h"

using namespace showme;

namespace {

constexpr int kRules = static_cast<int>(Rule::Count);
enum class Scene { Vram, Full, Idle, Lost, Critical, Fresh };

void fillScene(ViewData& v, Scene scene) {
    Snapshot& s = v.s;
    wcscpy_s(s.cpu.name, L"Beispiel-CPU"); s.cpu.logical = 12; s.cpu.physical = 6; s.cpu.baseMhz = 3700;
    s.cpu.load = s.cpu.clock = s.cpu.power = Avail::Ok;
    s.cpu.temperature = scene == Scene::Lost ? Avail::Off : Avail::Ok;
    s.mem = {128, 49.8, 92, 160, Avail::Ok, L'C'};
    wcscpy_s(s.gpu.name, L"Beispiel-GPU"); s.gpu.vramGb = 16; s.gpu.powerLimitW = 320; s.gpu.tempLimitC = 84; s.gpu.maxClockMhz = 3000;
    s.gpu.pcieGen = s.gpu.pcieGenMax = 4; s.gpu.pcieWidth = 16; s.gpu.pcieTheoretical = 31.5f; s.gpu.pciePeak = 25.8f; s.gpu.computeSeparate = true;
    s.gpu.engines = s.gpu.vendor = scene == Scene::Lost ? Avail::Failed : Avail::Ok;
    s.diskCount = 3; s.netCount = 1;
    constexpr const wchar_t* letters[] = {L"C:", L"D:", L"E: F:"};
    for (int d = 0; d < 3; ++d) {
        DiskInfo& k = s.disk[d];
        k.id = static_cast<uint64_t>(d) + 1; k.number = d; wcscpy_s(k.name, L"Beispiel-SSD 2TB"); wcscpy_s(k.letters, letters[d]); k.sizeGb = 2000; k.freeGb = 460 + 300 * d; k.ssd = k.nvme = d < 2;
        k.tempC = d < 2 ? 52.f : kMissing; k.tempWarnC = 82; k.tempCritC = 85; k.wearPercent = 7; k.sparePercent = 100; k.theoreticalMBs = d < 2 ? 7877.f : kMissing;
        k.peakReadMBs = 5200; k.peakWriteMBs = 3100; k.io = k.health = Avail::Ok;
    }
    NetInfo& n = s.net[0];
    wcscpy_s(n.name, L"Ethernet"); wcscpy_s(n.device, L"Beispiel-Adapter"); n.linkDown = n.linkUp = 1000; n.peakDown = 640; n.peakUp = 80; n.state = Avail::Ok;

    const bool vram = scene == Scene::Vram, full = scene == Scene::Full, idle = scene == Scene::Idle;
    for (int t = 0; t < 600; ++t) {
        const int age = 599 - t;
        const float wave = std::sin(static_cast<float>(t) * 0.7f), slow = std::sin(static_cast<float>(t) * 0.13f);
        const bool after = vram && age <= 22;
        s.clear();
        auto set = [&](Metric m, float x) { s.at(m) = x; };
        set(Metric::CpuTotal, idle ? 3 + wave : 23 + 2 * wave); set(Metric::CpuMaxCore, idle ? 9.f : 71.f);
        set(Metric::CpuClock, 4400 + 80 * wave); set(Metric::CpuEffective, idle ? 300.f : 1900.f); set(Metric::CpuPower, idle ? 32.f : 71 + 3 * wave); set(Metric::CpuLimit, 100);
        if (scene != Scene::Lost) set(Metric::CpuTemp, idle ? 41.f : 73.f);
        set(Metric::MemUsed, scene == Scene::Critical ? 97.f : 61.f); set(Metric::MemUsedGb, 78.2f); set(Metric::MemCommit, scene == Scene::Critical ? 99.f : 57.f);
        set(Metric::MemHardFaults, 40 + 30 * wave); set(Metric::MemPageOut, 0);
        if (scene != Scene::Lost || age > 18) {
            set(Metric::Gpu3D, idle ? 1.f : 4.f); set(Metric::GpuCompute, idle ? 0.f : after ? std::max(58.f, 98 - 8 * static_cast<float>(22 - age)) + 3 * wave : 98 + wave);
            set(Metric::GpuCopy, after ? 36.f : 8.f); set(Metric::GpuEncode, 0); set(Metric::GpuDecode, 0);
            const float p = vram ? std::min(98.f, 75 + 23 * static_cast<float>(std::max(0, 60 - age)) / 38) : idle ? 9.f : 74.f;
            set(Metric::GpuVram, p); set(Metric::GpuVramGb, p * 0.16f); set(Metric::GpuSharedGb, 0.4f); set(Metric::GpuMemCtl, after ? 44.f : 66.f);
            set(Metric::GpuPcieRx, after ? 21.4f : 1.6f); set(Metric::GpuPcieTx, after ? 2.8f : 1.2f); set(Metric::GpuPcieLoad, after ? 68.f : 5.f);
            set(Metric::GpuPower, idle ? 18.f : after ? 214.f : 305.f); set(Metric::GpuTemp, idle ? 38.f : 62.f); set(Metric::GpuClock, idle ? 210.f : 2700.f);
        }
        const float burst = slow > 0.6f ? 46 * slow : 3 + wave;
        for (int d = 0; d < 3; ++d) {
            const float k = d == 0 ? 1 : 0.1f;
            s.value[idx(d, DiskMetric::Read)] = burst * 30 * k; s.value[idx(d, DiskMetric::Write)] = burst * 8 * k; s.value[idx(d, DiskMetric::Active)] = std::max(0.f, burst * k);
            s.value[idx(d, DiskMetric::Latency)] = 0.2f + 0.1f * wave; s.value[idx(d, DiskMetric::Queue)] = 0.4f; s.value[idx(d, DiskMetric::Iops)] = 900;
        }
        s.value[idx(0, NetMetric::Down)] = 42 + 20 * slow; s.value[idx(0, NetMetric::Up)] = 8; s.value[idx(0, NetMetric::Errors)] = 0;
        for (int i = 0; i < 12; ++i) s.cpu.core[i] = std::clamp(idle ? 4 + 3 * wave : i == 3 ? 71.f : 12 + static_cast<float>(i) * 3 + 8 * wave, 0.f, 100.f);
        s.slot = t;
        v.h.push(t, 1, s.value);
        v.h.pushCores(t, 1, s.cpu.core, 12);
    }
    if (scene == Scene::Fresh) { v.h = History(); for (int t = 0; t < 7; ++t) v.h.push(t, 1, s.value); }

    v.d.load = full ? Load::Gpu : idle ? Load::Idle : Load::Normal;
    v.d.loadSince = 400;
    v.d.sensorLoss = scene == Scene::Lost;
    if (scene == Scene::Lost) v.d.lossSince = 580;
    if (vram) v.d.finding = {.rule = Rule::VramFull, .severity = Severity::Warning, .evidence = Evidence::Likely, .since = 577, .value = 98, .before = 98, .after = 61};
    if (scene == Scene::Critical) v.d.finding = {.rule = Rule::MemoryExhausted, .severity = Severity::Critical, .evidence = Evidence::Confirmed, .since = 560, .value = 99};
    constexpr const wchar_t* names[] = {L"Cinema 4D.exe", L"AfterFX.exe", L"dwm.exe", L"explorer.exe", L"Beispiel mit einem sehr langen Namen.exe"};
    v.rates = true;
    for (int k = 0; k < kTopKinds; ++k) {
        v.topCount[k] = 5;
        for (int i = 0; i < 5; ++i) {
            ProcessRow& p = v.top[k][i];
            const float w = 1.f / static_cast<float>((i + 1) * (i + 1));
            wcscpy_s(p.name, names[i]); p.instances = 1; p.cpu = 14 * w; p.memGb = 41 * w; p.ioRead = 280 * w; p.ioWrite = 60 * w; p.hardFaults = 30 * w;
            p.gpu = 58 * w * w; p.vramGb = 14.1f * w * w; p.sharedGb = 0.2f * w;
        }
    }
}

bool save(const Canvas& c, const wchar_t* path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"wb") || !f) return false;
    const DWORD bytes = static_cast<DWORD>(c.width() * c.height() * 4);
    const BITMAPFILEHEADER head{0x4D42, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + bytes, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    const BITMAPINFOHEADER info{sizeof(info), c.width(), -c.height(), 1, 32, BI_RGB, bytes, 0, 0, 0, 0};
    fwrite(&head, sizeof(head), 1, f); fwrite(&info, sizeof(info), 1, f); fwrite(c.pixels(), 1, bytes, f);
    return fclose(f) == 0;
}

double ms() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return static_cast<double>(t.QuadPart) * 1000 / static_cast<double>(f.QuadPart); }

// Passt jeder Befundtext in beiden Sprachen in seine Zeile? Meldet alles, was gekürzt würde.
int texts() {
    static Canvas canvas;
    if (!canvas.open(960, 1080, 192)) return 1;
    int cut = 0, seen = 0;
    float widest = 0;
    canvas.frame(kDark.bg, [&] {
        auto fits = [&](const Text& x, Style style, float room, int rule) {
            ++seen;
            const float w = canvas.textWidth(x.c_str(), style);
            widest = std::max(widest, w / room);
            if (w > room) { ++cut; printf("%s Regel %d, %.0f statt %.0f: %ls\n", english ? "en" : "de", rule, w, room, x.c_str()); }
        };
        for (int k = 0; k < 2; ++k) {
            english = k == 1;
            const Story hello = welcome();
            fits(hello.title, Style::Title, 340, -1);
            for (int i = 0; i < 3; ++i) fits(hello.line[i].text, Style::Body, i < 2 ? 412.f : kLastLine, -1);
        }
        for (int variant = 0; variant < 2 * kRules * 6; ++variant) {
            english = variant % 2;
            const int rule = variant / 2 % kRules, kind = variant / (2 * kRules);
            const auto data = std::make_unique<ViewData>();
            fillScene(*data, Scene::Full);
            data->d.finding = {.rule = static_cast<Rule>(rule), .severity = Severity::Critical, .evidence = static_cast<Evidence>(kind % 3), .since = 480, .device = static_cast<Rule>(rule) == Rule::NetErrors ? 0 : 2,
                               .value = kind == 5 ? 0.f : 98.f, .cores = kind > 2 ? 12 : 1, .ramFull = kind > 2, .before = 2700, .after = 1980};
            const Story story = describe(Reading(*data, {}));
            fits(story.title, Style::Title, 440 - 12 - canvas.textWidth(tr(L"1 Säule = 2 s", L"1 column = 2 s"), Style::Small), rule);
            for (int i = 0; i < 3; ++i) fits(story.line[i].text, Style::Body, i < 2 ? 412.f : kLastLine, rule);
            fits(story.sentence, Style::Body, 686, rule);
            // Derselbe Befund als zweiter hinter einem anderen
            std::swap(data->d.finding, data->d.second);
            data->d.finding = {.rule = Rule::MemoryPressure, .severity = Severity::Critical, .evidence = Evidence::Confirmed, .since = 480, .value = 98};
            data->d.active = 4;
            fits(describe(Reading(*data, {})).line[2].text, Style::Body, kLastLine, rule);
        }
    });
    printf("%d Texte, %d zu lang, der längste füllt %.0f %% seiner Zeile\n", seen, cut, widest * 100);
    return cut != 0;
}

// Zeichnet alle Seiten mit allen Beispielszenen in beiden Sprachen und meldet Texte, die gekürzt werden, aus dem Bild ragen,
// einander überdecken oder in einen Balken laufen. Der absichtlich überlange Prozessname darf gekürzt werden.
struct Placed { float x, y, w, h; std::wstring text; bool cut; };
std::vector<Placed> g_placed;

int layout() {
    static Canvas canvas;
    canvas.onDrawn = [](const Canvas::Drawn& d) { g_placed.push_back({d.x, d.y, d.w, d.h, d.text ? d.text : L"", d.cut}); };
    int texts = 0;
    std::set<std::wstring> found;
    for (int variant = 0; variant < 2 * 2 * 6 * (2 + kResources); ++variant) {
        english = variant & 1;
        const int scene = variant / 4 % 6, page = variant / 24;
        const auto data = std::make_unique<ViewData>();
        fillScene(*data, static_cast<Scene>(scene));
        ViewState state;
        state.tenMinutes = variant & 2;
        state.focus = followBusiest(*data, {});
        state.page = page == 0 ? Page::Quick : page == 1 ? Page::Settings : Page::Detail;
        state.resource = static_cast<Resource>(std::max(0, page - 2));
        if (page > 1 && (state.resource == Resource::Vram || state.resource == Resource::Pcie)) continue;
        const Reading r(*data, state.focus);
        const Size size = page > 1 ? detailSize(r, state.resource) : page ? kSettingsSize : kQuickSize;
        if (!canvas.open(static_cast<int>(size.w * 2), static_cast<int>(size.h * 2), 192)) return 1;
        Elements elements;
        g_placed.clear();
        canvas.frame(kDark.bg, [&] {
            Painter p{canvas, kDark, elements, state};
            if (page == 0) p.quick(r); else if (page == 1) p.settings({}, true, static_cast<TempSetting>(scene % 5), scene % 2 == 0); else p.detail(r);
        });
        auto report = [&](const wchar_t* what, const Placed& a, const std::wstring& b) {
            const wchar_t* const where = page == 0 ? L"Übersicht" : page == 1 ? L"Einstellungen" : resourceName(state.resource);
            found.insert(std::wstring(english ? L"en " : L"de ") + where + L": " + a.text + L"  " + what + L"  " + b);
        };
        for (size_t i = 0; i < g_placed.size(); ++i) {
            const Placed& a = g_placed[i];
            if (a.text.empty()) continue;
            ++texts;
            if (a.cut && a.text.find(L"sehr langen Namen") == std::wstring::npos) report(L"gekürzt", a, L"");
            if (a.x < 8 || a.x + a.w > size.w - 8 || a.y + a.h > size.h) report(L"ragt hinaus", a, L"");
            for (size_t k = 0; k < g_placed.size(); ++k) {
                const Placed& b = g_placed[k];
                if (k == i || (!b.text.empty() && k < i)) continue;
                const float across = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x), down = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
                if (across < 1 || down < 5) continue;
                if (!b.text.empty()) report(L"überdeckt", a, b.text);
                else if (a.x < b.x - 0.5f || a.x + a.w > b.x + b.w + 0.5f) report(L"läuft in eine Fläche", a, L"");
            }
        }
    }
    for (const std::wstring& f : found) printf("%ls\n", f.c_str());
    printf("%d Texte auf allen Seiten, %zu Auffälligkeiten\n", texts, found.size());
    return !found.empty();
}

// Echte Messwerte, gezeichnet vom selben Code wie im Fenster: jede Seite hell und dunkel aus demselben Moment.
int live(const wchar_t* folder, float dpi) {
    static Canvas canvas;
    Settings settings;
    const auto sampler = std::make_unique<Sampler>(settings.limits);
    sampler->setVisible(true);
    if (!sampler->start(nullptr, 0)) return 1;
    Sleep(65000);
    const auto data = std::make_unique<ViewData>();
    sampler->read([&](const Snapshot& s, const History& h, const Analyzer& a, const ProcessScanner& p) {
        data->s = s;
        data->h = h;
        data->d = a.current();
        data->copyProcesses(p);
    });
    sampler->stop();
    data->limits = settings.limits;
    ViewState state;
    state.focus = followBusiest(*data, {});
    const Reading r(*data, state.focus);
    constexpr const wchar_t* names[] = {L"cpu", L"gpu", L"vram", L"ram", L"pcie", L"disk", L"net"};
    wchar_t path[MAX_PATH];
    for (int variant = 0; variant < 4; ++variant) {
        const int light = variant & 1;
        english = variant > 1;
        const Theme& theme = light ? kLight : kDark;
        const wchar_t* const suffix = variant == 0 ? L"de-dark" : variant == 1 ? L"de-light" : variant == 2 ? L"en-dark" : L"en-light";
        for (int page = 0; page < 2 + kResources; ++page) {  // Übersicht, Einstellungen, dann je Ressource
            state.resource = static_cast<Resource>(std::max(0, page - 2));
            if (page > 1 && (state.resource == Resource::Vram || state.resource == Resource::Pcie)) continue;
            state.page = page == 0 ? Page::Quick : page == 1 ? Page::Settings : Page::Detail;
            const Size size = page > 1 ? detailSize(r, state.resource) : page ? kSettingsSize : kQuickSize;
            if (!canvas.open(static_cast<int>(std::lround(size.w * dpi / 96)), static_cast<int>(std::lround(size.h * dpi / 96)), dpi)) return 1;
            Elements elements;
            if (!canvas.frame(theme.bg, [&] {
                    Painter p{canvas, theme, elements, state};
                    if (page == 0) p.quick(r); else if (page == 1) p.settings(settings, false, cpuTempSetting() == TempSetting::Outdated ? TempSetting::On : cpuTempSetting(), data->s.gpu.vendor != Avail::Unsupported); else p.detail(r);
                })) return 2;
            swprintf_s(path, L"%s\\%s-%s.bmp", folder, page == 0 ? L"quick-view" : page == 1 ? L"settings" : names[page - 2], suffix);
            if (!save(canvas, path)) return 3;
            printf("%ls\n", path);
        }
        // Tray-Icons in der Größe für 200 Prozent, je Ressource mit ihrer gemessenen Last
        if (!canvas.open(kResources * 48, 48, 96)) return 1;
        canvas.frame(light ? 0xEEEEEE : 0x202020, [] {});
        uint32_t* const px = const_cast<uint32_t*>(canvas.pixels());
        TrayPicture tray;
        for (int k = 0; k < kResources; ++k) {
            const Resource res = static_cast<Resource>(k);
            const float load = trayLoad(data->s, data->h, res, settings.limits);
            tray.draw(32, res, load, has(load) ? static_cast<TrayState>(0) : static_cast<TrayState>(4), theme);
            for (int y = 0; y < tray.size; ++y)
                for (int x = 0; x < tray.size; ++x)
                    if (const uint32_t c = tray.pixel[y * tray.size + x]) px[(8 + y) * canvas.width() + k * 48 + 8 + x] = c;
        }
        swprintf_s(path, L"%s\\tray-%s.bmp", folder, suffix);
        if (!save(canvas, path)) return 3;
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (const int helper = nvidiaHelperMain(argc, argv); helper >= 0) return helper;
    if (argc > 1 && !wcscmp(argv[1], L"--en")) { english = true; --argc; ++argv; }
    if (argc > 1 && !wcscmp(argv[1], L"--texts")) return texts();
    if (argc > 1 && !wcscmp(argv[1], L"--layout")) return layout();
    if (argc > 2 && !wcscmp(argv[1], L"--live")) return live(argv[2], static_cast<float>(argc > 3 ? _wtoi(argv[3]) : 200) * 0.96f);
    const wchar_t* folder = argc > 1 ? argv[1] : L".";
    const float dpi = static_cast<float>(argc > 2 ? _wtoi(argv[2]) : 200) * 0.96f;
    const wchar_t* const only = argc > 3 ? argv[3] : nullptr;
    constexpr const wchar_t* sceneName[] = {L"vram", L"volllast", L"leerlauf", L"ausfall", L"kritisch", L"start"};
    static Canvas canvas;
    for (int i = 0; i < 6; ++i) {
        const auto data = std::make_unique<ViewData>();
        fillScene(*data, static_cast<Scene>(i));
        ViewState state;
        state.focus = followBusiest(*data, {});
        for (int page = 0; page < (i == 0 || i == 3 ? 1 + kResources : 1); ++page) {
            const Resource res = static_cast<Resource>(std::max(0, page - 1));
            if (page && (res == Resource::Vram || res == Resource::Pcie)) continue;
            state.page = page ? Page::Detail : Page::Quick;
            state.resource = res;
            const Reading r(*data, state.focus);
            const Size size = page ? detailSize(r, res) : kQuickSize;
            for (int light = 0; light < 2; ++light) {
                const Theme& theme = light ? kLight : kDark;
                if (!canvas.open(static_cast<int>(std::lround(size.w * dpi / 96)), static_cast<int>(std::lround(size.h * dpi / 96)), dpi)) return 1;
                wchar_t path[MAX_PATH];
                swprintf_s(path, L"%s\\%s-%s-%s.bmp", folder, page ? resourceName(res) : L"quick", sceneName[i], light ? L"hell" : L"dunkel");
                if (only && !wcsstr(path, only)) continue;
                Elements elements;
                double best = 1e9;
                for (int n = 0; n < 5; ++n) {
                    const double start = ms();
                    elements.count = 0;
                    const bool ok = canvas.frame(theme.bg, [&] { Painter p{canvas, theme, elements, state}; if (page) p.detail(r); else p.quick(r); });
                    if (!ok) return 2;
                    best = std::min(best, ms() - start);
                }
                if (!save(canvas, path)) return 3;
                printf("%ls %.1f ms\n", path, best);
            }
        }
    }
    for (int light = 0; light < 2; ++light) {
        const Theme& theme = light ? kLight : kDark;
        ViewState state;
        state.page = Page::Settings;
        Settings settings;
        settings.extraIcons = 2;
        Elements elements;
        if (!canvas.open(static_cast<int>(std::lround(kSettingsSize.w * dpi / 96)), static_cast<int>(std::lround(kSettingsSize.h * dpi / 96)), dpi)) return 1;
        canvas.frame(theme.bg, [&] { Painter p{canvas, theme, elements, state}; p.settings(settings, true, light ? TempSetting::NoPawnIo : TempSetting::Outdated, true); });
        wchar_t path[MAX_PATH];
        swprintf_s(path, L"%s\\einstellungen-%s.bmp", folder, light ? L"hell" : L"dunkel");
        if (!save(canvas, path)) return 3;

        // Alle Tray-Icons: je Zeile eine Größe, je Ressource Normal, Engpass, Kritisch, Pause, Ohne Werte
        if (!canvas.open(35 * 44, 7 * 44, 96)) return 1;
        constexpr int sizes[] = {16, 20, 24, 28, 32, 36, 40};
        canvas.frame(light ? 0xEEEEEE : 0x202020, [] {});
        uint32_t* const px = const_cast<uint32_t*>(canvas.pixels());
        TrayPicture tray;
        for (int row = 0; row < 7; ++row)
            for (int k = 0; k < 35; ++k) {
                tray.draw(sizes[row], static_cast<Resource>(k / 5), k % 5 == 1 ? 98.f : k % 5 == 2 ? 100.f : 62.f, static_cast<TrayState>(k % 5), theme);
                for (int y = 0; y < tray.size; ++y)
                    for (int x = 0; x < tray.size; ++x)
                        if (const uint32_t c = tray.pixel[y * tray.size + x]) px[(row * 44 + 2 + y) * canvas.width() + k * 44 + 2 + x] = c;
            }
        swprintf_s(path, L"%s\\tray-%s.bmp", folder, light ? L"hell" : L"dunkel");
        if (!save(canvas, path)) return 3;
    }
    return 0;
}
