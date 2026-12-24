#include "app/flyout.h"
#include <algorithm>
#include <cmath>
#include <delayimp.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <shellapi.h>
#include "app/access.h"
#include "ui/resource.h"

namespace showme {

namespace {

constexpr wchar_t kClass[] = L"ShowMe.Flyout";
constexpr float kMargin = 12;

float dpiOf(HMONITOR monitor) {
    // Ohne shcore: ein Fenster auf dem Monitor kennt seine DPI, hier genügt die Taskleiste dieses Monitors.
    UINT x = 96, y = 96;
    using Get = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    if (const HMODULE m = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (const auto get = reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(m, "GetDpiForMonitor")))) get(monitor, 0, &x, &y);
        FreeLibrary(m);
    }
    return static_cast<float>(x);
}

} // namespace

bool Flyout::open(Page page) {
    if (window_) {
        go(page, state_.resource);
        SetForegroundWindow(window_);
        return true;
    }
    static ATOM registered = 0;
    if (!registered) {
        WNDCLASSEXW c{sizeof(c)};
        c.lpfnWndProc = procedure;
        c.hInstance = GetModuleHandleW(nullptr);
        c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        c.lpszClassName = kClass;
        registered = RegisterClassExW(&c);
    }
    data_.reset(new (std::nothrow) ViewData);
    if (!data_) return false;
    theme_ = windowTheme();
    state_ = {};
    state_.page = page;
    keyboardId_ = band_ = -1;
    tracking_ = false;
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"Show Me", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) { data_.reset(); return false; }
    applyFrame();
    copyData();
    place();
    if (!canvas_.isOpen()) { close(); return false; }
    sampler_.setVisible(true);
    ShowWindow(window_, SW_SHOWNORMAL);
    SetForegroundWindow(window_);
    return true;
}

void Flyout::greet() {
    if (!open(Page::Quick)) return;
    state_.welcome = true;
    redraw();
}

void Flyout::close() {
    if (!window_) return;
    const HWND old = window_;
    window_ = nullptr;
    SetWindowLongPtrW(old, GWLP_USERDATA, 0);
    if (access_) { access_->detach(old); access_ = nullptr; }
    DestroyWindow(old);
    for (HICON& i : icon_) if (i) { DestroyIcon(i); i = nullptr; }
    sampler_.setVisible(false);
    canvas_.close();
    data_.reset();
    elements_.count = 0;
    __FUnloadDelayLoadedDLL2("d2d1.dll");
    __FUnloadDelayLoadedDLL2("DWrite.dll");
    releaseHeapCaches();
}

// Der Heap hält freigegebene Blöcke für spätere Anfragen vor. Im Tray braucht sie niemand mehr.
void Flyout::releaseHeapCaches() {
    HEAP_OPTIMIZE_RESOURCES_INFORMATION all{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0};
    HeapSetInformation(nullptr, HeapOptimizeResources, &all, sizeof(all));
}

void Flyout::applyFrame() {
    const DWM_WINDOW_CORNER_PREFERENCE round = DWMWCP_ROUND;
    const COLORREF line = RGB(theme_.line >> 16 & 255, theme_.line >> 8 & 255, theme_.line & 255);
    const BOOL still = TRUE;
    DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    DwmSetWindowAttribute(window_, DWMWA_BORDER_COLOR, &line, sizeof(line));
    DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof(still));
    const UINT dpi = GetDpiForWindow(window_);
    for (int i = 0; i < 2; ++i) {
        const int px = GetSystemMetricsForDpi(i ? SM_CXICON : SM_CXSMICON, dpi);
        const HICON fresh = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_CHIP + settings_.appIcon), IMAGE_ICON, px, px, 0));
        SendMessageW(window_, WM_SETICON, i ? ICON_BIG : ICON_SMALL, reinterpret_cast<LPARAM>(fresh));
        if (icon_[i]) DestroyIcon(icon_[i]);
        icon_[i] = fresh;
    }
}

void Flyout::copyData() {
    sampler_.read([&](const Snapshot& s, const History& h, const Analyzer& a, const ProcessScanner& p) {
        const Moves moves(data_->s, s);
        if (moves.any) {
            // Die Auswahl gilt dem Gerät, nicht dem Platz. Ist es weg, wählt Show Me wieder selbst.
            Focus& f = state_.focus;
            if ((f.disk = moves.diskNow(f.disk)) < 0) state_.pinnedDisk = false;
            if ((f.net = moves.netNow(f.net)) < 0) state_.pinnedNet = false;
        }
        data_->s = s;
        data_->h = h;
        data_->d = a.current();
        data_->copyProcesses(p);
    });
    data_->limits = settings_.limits;
    data_->paused = sampler_.paused();
    const Focus next = followBusiest(*data_, state_.focus);
    if (!state_.pinnedDisk || state_.focus.disk >= data_->s.diskCount) { state_.focus.disk = next.disk; state_.pinnedDisk = false; }
    if (!state_.pinnedNet || state_.focus.net >= data_->s.netCount) { state_.focus.net = next.net; state_.pinnedNet = false; }
    // Ein Befund zeigt auf ein bestimmtes Laufwerk oder einen Adapter; dieser steht dann im Bild.
    const Finding& f = data_->d.finding;
    if (f.severity != Severity::None && causeOf(f.rule) == Resource::Disk && f.device >= 0 && f.device < data_->s.diskCount && !state_.pinnedDisk) state_.focus.disk = f.device;
    if (f.severity != Severity::None && f.rule == Rule::NetErrors && f.device >= 0 && f.device < data_->s.netCount && !state_.pinnedNet) state_.focus.net = f.device;
}

// Größe und Ort: 12 vom Rand der Arbeitsfläche, an der Seite der Taskleiste, über dem Icon.
void Flyout::place() {
    const RECT a = host_.anchor();
    const bool known = a.right > a.left;
    POINT mid{(a.left + a.right) / 2, (a.top + a.bottom) / 2};
    if (!known) GetCursorPos(&mid);
    const HMONITOR monitor = MonitorFromPoint(mid, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(monitor, &info);
    const RECT& w = info.rcWork;
    float dpi = dpiOf(monitor);
    const Size size = state_.page == Page::Detail ? detailSize(Reading(*data_, state_.focus), state_.resource) : state_.page == Page::Settings ? kSettingsSize : kQuickSize;
    const float roomX = static_cast<float>(w.right - w.left), roomY = static_cast<float>(w.bottom - w.top);
    // Passt die Breite oder eine feste Höhe nicht, wird kleiner gezeichnet; die Detail View scrollt sonst.
    const float needY = state_.page == Page::Detail ? 360.f : size.h;
    dpi = std::max(48.f, std::floor(std::min({dpi, 96 * roomX / (size.w + 2 * kMargin), 96 * roomY / (needY + 2 * kMargin)})));
    const float k = dpi / 96;
    const int margin = static_cast<int>(std::lround(kMargin * k));
    const int cx = static_cast<int>(std::lround(size.w * k)), cy = std::min(static_cast<int>(std::lround(size.h * k)), static_cast<int>(w.bottom - w.top) - 2 * margin);

    const RECT& m = info.rcMonitor;
    const bool top = w.top > m.top, left = w.left > m.left, right = w.right < m.right;
    const long lowX = w.left + margin, highX = std::max<long>(lowX, w.right - margin - cx), lowY = w.top + margin, highY = std::max<long>(lowY, w.bottom - margin - cy);
    long x = std::clamp<long>(mid.x - cx / 2, lowX, highX), y = highY;
    if (top) y = lowY;
    if (left || right) { x = left ? lowX : highX; y = std::clamp<long>(mid.y - cy / 2, lowY, highY); }
    if (!canvas_.open(cx, cy, dpi)) return;
    SetWindowPos(window_, nullptr, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
    paint();
}

void Flyout::paint() {
    if (!canvas_.isOpen()) return;
    const Reading r(*data_, state_.focus);
    const bool autostart = state_.page == Page::Settings && autostartEnabled();
    const bool nvidia = data_->s.gpu.vendor != Avail::Unsupported;
    const TempSetting temperature = state_.page == Page::Settings ? cpuTempSetting() : TempSetting::Off;
    bool ok = false;
    for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
        if (!canvas_.isOpen()) { place(); return; }
        ok = canvas_.frame(theme_.bg, [&] {
            if (canvas_.firstPass()) elements_.count = 0;
            Painter p{canvas_, theme_, elements_, state_};
            switch (state_.page) {
                case Page::Quick: p.quick(r); break;
                case Page::Detail: p.detail(r); break;
                default: p.settings(settings_, autostart, temperature, nvidia); break;
            }
            if (!canvas_.firstPass()) if (const int k = elements_.find(keyboardId_); k >= 0) p.focusRing(elements_.item[k]);
        });
        if (!ok && canvas_.isOpen()) break;
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void Flyout::refresh() {
    if (!window_) return;
    copyData();
    redraw();
}

void Flyout::redraw() {
    if (!window_) return;
    if (state_.page == Page::Detail) {
        // Kommt ein Laufwerk hinzu, ändert sich die Höhe.
        const Size s = detailSize(Reading(*data_, state_.focus), state_.resource);
        RECT now;
        GetClientRect(window_, &now);
        const int want = static_cast<int>(std::lround(s.h * canvas_.scale()));
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &info);
        const int most = static_cast<int>(info.rcWork.bottom - info.rcWork.top - 2 * std::lround(kMargin * canvas_.scale()));
        if (std::min(want, most) != now.bottom) { place(); return; }
    }
    paint();
}

void Flyout::go(Page page, Resource r) {
    const bool same = page == state_.page && r == state_.resource;
    if (same) return;
    const Resource from = state_.resource;
    const Page before = state_.page;
    state_.page = page;
    state_.resource = r;
    state_.scroll = 0;
    state_.copied = false;
    state_.hover = state_.column = -1;
    if (keyboardId_ >= 0) keyboardId_ = page == Page::Quick && before == Page::Detail ? act::kOpen + static_cast<int>(from) : page == Page::Quick ? act::kOpen : act::kBack;
    place();
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(window_, &p);
    pointer(static_cast<float>(p.x) / canvas_.scale(), static_cast<float>(p.y) / canvas_.scale());
    if (access_) access_->pageChanged();
}

// ---- Eingaben --------------------------------------------------------------------------------

void Flyout::pointer(float x, float y) {
    const int hoverBefore = state_.hover, columnBefore = state_.column;
    const float xBefore = state_.mouseX;
    state_.mouseX = x; state_.mouseY = y;
    state_.hover = elements_.hit(x, y);
    state_.column = hoverColumn(state_, elements_);
    // In der Detail View wandert ein Band durch den Hauptverlauf, eine Säule ist 5 breit.
    auto band = [&](float v) { return v >= 20 && v < 320 && y >= kDetailFieldTop - state_.scroll && y < kDetailFieldBottom - state_.scroll ? static_cast<int>(v / 5) : -1; };
    if (hoverBefore != state_.hover || columnBefore != state_.column || (state_.page == Page::Detail && (band(x) != band(xBefore) || band(x) != band_))) {
        band_ = band(x);
        paint();
    }
}

void Flyout::invoke(int id) {
    auto changed = [&] { host_.settingsChanged(); paint(); };
    if (id >= act::kOpen && id < act::kOpen + kResources) {
        go(Page::Detail, static_cast<Resource>(id - act::kOpen));
    } else if (id == act::kBack) {
        go(Page::Quick, state_.resource);
    } else if (id == act::kMinute || id == act::kTenMinutes) {
        state_.tenMinutes = id == act::kTenMinutes;
        paint();
    } else if (id >= act::kDisk && id < act::kDisk + kMaxDisks) {
        state_.focus.disk = id - act::kDisk;
        state_.pinnedDisk = true;
        paint();
    } else if (id >= act::kNet && id < act::kNet + kMaxNets) {
        state_.focus.net = id - act::kNet;
        state_.pinnedNet = true;
        paint();
    } else if (id >= act::kAppIcon && id < act::kAppIcon + 4) {
        settings_.appIcon = id - act::kAppIcon;
        applyFrame();
        changed();
    } else if (id >= act::kLanguage && id < act::kLanguage + 3) {
        settings_.language = id - act::kLanguage;
        settings_.applyLanguage();
        changed();
    } else if (id == act::kAutostart) {
        host_.autostartToggled();
        paint();
    } else if (id == act::kSettings) {
        go(Page::Settings, state_.resource);
    } else if (id == act::kCpuTemp || id == act::kCpuTempRenew) {
        host_.cpuTempToggled(id == act::kCpuTempRenew);
    } else if (id == act::kPawnIo) {
        ShellExecuteW(nullptr, L"open", L"https://pawnio.eu", nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == act::kDefaults) {
        settings_.limits = {};
        data_->limits = settings_.limits;
        changed();
    } else if (id == act::kCopyInfo) {
        state_.copied = copyInfo();
        paint();
    } else if (id == act::kVendor) {
        settings_.vendorAlways = !settings_.vendorAlways;
        changed();
    } else if (id == act::kNotify) {
        settings_.notify = !settings_.notify;
        changed();
    } else if (id >= act::kExtra && id < act::kExtra + kResources) {
        settings_.extraIcons ^= 1u << (id - act::kExtra);
        changed();
    } else if (id >= act::kStep && id < act::kStep + 2 * static_cast<int>(Step::Count)) {
        const Step which = static_cast<Step>((id - act::kStep) / 2);
        float& v = stepValue(settings_, which);
        const float next = stepped(which, v, (id - act::kStep) % 2 ? 1 : -1);
        if (next != v) { v = next; data_->limits = settings_.limits; changed(); }
    }
    if (access_) access_->changed(id);
}

// Nächstes Element in Pfeilrichtung: Abstand entlang der Richtung zählt einfach, quer dazu doppelt.
void Flyout::moveFocus(int dx, int dy) {
    const int now = elements_.find(keyboardId_);
    int best = -1;
    if (now < 0) {
        best = state_.page == Page::Quick ? 0 : elements_.count ? 0 : -1;
    } else {
        const Element& a = elements_.item[now];
        float least = 1e9f;
        for (int i = 0; i < elements_.count; ++i) {
            const Element& b = elements_.item[i];
            const float x = b.x + b.w / 2 - a.x - a.w / 2, y = b.y + b.h / 2 - a.y - a.h / 2;
            const float along = x * static_cast<float>(dx) + y * static_cast<float>(dy), across = std::fabs(x * static_cast<float>(dy)) + std::fabs(y * static_cast<float>(dx));
            if (i == now || along < 1 || b.id >= act::kInfo) continue;
            if (along + 2 * across < least) { least = along + 2 * across; best = i; }
        }
    }
    if (best < 0) return;
    keyboardId_ = elements_.item[best].id;
    reveal();
    paint();
    if (access_) access_->focused(keyboardId_);
}

// Rollt die Seite so weit, dass das Element mit dem Tastaturfokus ganz zu sehen ist. Der Kopf steht fest.
void Flyout::reveal() {
    const int i = elements_.find(keyboardId_);
    if (state_.page != Page::Detail || i < 0 || keyboardId_ < act::kDisk) return;
    const Element& e = elements_.item[i];
    const float low = 64, high = static_cast<float>(canvas_.height()) / canvas_.scale() - 8;
    if (e.y < low) state_.scroll -= low - e.y;
    else if (e.y + e.h > high) state_.scroll += e.y + e.h - high;
}

// Für Fehlerberichte: Geräte, Versionen und Grenzwerte, ohne Seriennummern, Namen des Rechners oder Programme.
bool Flyout::copyInfo() const {
    wchar_t text[4096], build[32]{}, release[32]{};
    DWORD revision = 0, bytes = sizeof(build);
    constexpr wchar_t kWindows[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    RegGetValueW(HKEY_LOCAL_MACHINE, kWindows, L"CurrentBuild", RRF_RT_REG_SZ, nullptr, build, &bytes);
    bytes = sizeof(release);
    RegGetValueW(HKEY_LOCAL_MACHINE, kWindows, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, release, &bytes);
    bytes = sizeof(revision);
    RegGetValueW(HKEY_LOCAL_MACHINE, kWindows, L"UBR", RRF_RT_REG_DWORD, nullptr, &revision, &bytes);
    const Snapshot& s = data_->s;
    const Thresholds& l = settings_.limits;
    int n = swprintf_s(text, L"Show Me %s\r\nWindows %s, %s.%lu\r\nCPU: %s, %d/%d\r\nRAM: %.1f GB\r\nGPU: %s, %.1f GB, PCIe %d.0 x %d\r\n", SHOWME_VERSION, release, build, revision,
                       s.cpu.name, s.cpu.physical, s.cpu.logical, s.mem.totalGb, s.gpu.name, s.gpu.vramGb, s.gpu.pcieGen, s.gpu.pcieWidth);
    for (int i = 0; i < s.diskCount; ++i)
        n += swprintf_s(text + n, std::size(text) - static_cast<size_t>(n), L"%s: %s, %s, %.0f GB\r\n", tr(L"Laufwerk", L"Drive"), s.disk[i].name, s.disk[i].nvme ? L"NVMe" : s.disk[i].ssd ? L"SSD" : L"HDD", s.disk[i].sizeGb);
    for (int i = 0; i < s.netCount; ++i)
        n += swprintf_s(text + n, std::size(text) - static_cast<size_t>(n), L"%s: %s, %.0f/%.0f Mbit/s\r\n", tr(L"Netz", L"Network"), s.net[i].device, s.net[i].linkDown, s.net[i].linkUp);
    n += swprintf_s(text + n, std::size(text) - static_cast<size_t>(n), L"%s: VRAM %.0f %%, Commit %.0f %%, GPU %.0f °C, Internet %.0f/%.0f Mbit/s\r\n", tr(L"Grenzwerte", L"Limits"),
                    l.vramPercent, l.commitPercent, l.gpuHotC, l.internetDownMbit, l.internetUpMbit);
    const HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(n) + 1) * sizeof(wchar_t));
    if (!block) return false;
    if (void* const to = GlobalLock(block)) { memcpy(to, text, (static_cast<size_t>(n) + 1) * sizeof(wchar_t)); GlobalUnlock(block); }
    bool done = false;
    if (OpenClipboard(window_)) {
        done = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block);
        CloseClipboard();
    }
    if (!done) GlobalFree(block);
    return done;
}

void Flyout::key(WPARAM k) {
    switch (k) {
        case VK_ESCAPE:
            if (state_.page == Page::Quick) close(); else go(Page::Quick, state_.resource);
            break;
        case VK_BACK: if (state_.page != Page::Quick) go(Page::Quick, state_.resource); break;
        case VK_LEFT: moveFocus(-1, 0); break;
        case VK_RIGHT: moveFocus(1, 0); break;
        case VK_UP: moveFocus(0, -1); break;
        case VK_DOWN: moveFocus(0, 1); break;
        case VK_TAB: {
            if (!elements_.count) break;
            const int now = elements_.find(keyboardId_), step = GetKeyState(VK_SHIFT) < 0 ? elements_.count - 1 : 1;
            int next = now < 0 ? 0 : (now + step) % elements_.count;
            for (int i = 0; i < elements_.count && elements_.item[next].id >= act::kInfo; ++i) next = (next + step) % elements_.count;
            keyboardId_ = elements_.item[next].id;
            reveal();
            paint();
            if (access_) access_->focused(keyboardId_);
            break;
        }
        case VK_RETURN: case VK_SPACE: if (elements_.find(keyboardId_) >= 0) invoke(keyboardId_); break;
        case VK_PRIOR: case VK_NEXT: state_.scroll += k == VK_NEXT ? 300.f : -300.f; if (state_.page == Page::Detail) paint(); break;
        default: break;
    }
}

LRESULT CALLBACK Flyout::procedure(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_NCCREATE) {
        Flyout* const self = static_cast<Flyout*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
        self->window_ = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    Flyout* const self = reinterpret_cast<Flyout*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    return self && self->data_ ? self->handle(m, a, b) : DefWindowProcW(w, m, a, b);
}

LRESULT Flyout::handle(UINT m, WPARAM a, LPARAM b) {
    const float k = canvas_.isOpen() ? canvas_.scale() : 1;
    const float x = static_cast<float>(GET_X_LPARAM(b)) / k, y = static_cast<float>(GET_Y_LPARAM(b)) / k;
    switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT p;
            const HDC dc = BeginPaint(window_, &p);
            BitBlt(dc, p.rcPaint.left, p.rcPaint.top, p.rcPaint.right - p.rcPaint.left, p.rcPaint.bottom - p.rcPaint.top, canvas_.dc(), p.rcPaint.left, p.rcPaint.top, SRCCOPY);
            EndPaint(window_, &p);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEMOVE:
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, window_, 0};
                tracking_ = TrackMouseEvent(&t) != FALSE;
            }
            pointer(x, y);
            return 0;
        case WM_MOUSELEAVE:
            tracking_ = false;
            pointer(-1, -1);
            return 0;
        case WM_LBUTTONUP: {
            if (keyboardId_ >= 0) { keyboardId_ = -1; }
            const int hit = elements_.hit(x, y);
            if (hit >= 0) invoke(elements_.item[hit].id);
            return 0;
        }
        case WM_XBUTTONUP: if (state_.page != Page::Quick) go(Page::Quick, state_.resource); return TRUE;
        case WM_MOUSEWHEEL:
            if (state_.page != Page::Detail) return 0;
            state_.scroll -= static_cast<float>(GET_WHEEL_DELTA_WPARAM(a)) / WHEEL_DELTA * 60;
            paint();
            return 0;
        case WM_KEYDOWN: key(a); return 0;
        case WM_ACTIVATE:
            if (LOWORD(a) == WA_INACTIVE) {
                lostFocusAt_ = GetTickCount64();
                // Erst nach dieser Nachricht zerstören.
                PostMessageW(window_, WM_CLOSE, 0, 0);
            }
            return 0;
        case WM_CLOSE: close(); return 0;
        case WM_SETTINGCHANGE: case WM_SYSCOLORCHANGE: case WM_THEMECHANGED:
            theme_ = windowTheme();
            applyFrame();
            place();
            return 0;
        case WM_DISPLAYCHANGE: case WM_DPICHANGED: place(); return 0;
        case WM_GETOBJECT:
            if (static_cast<long>(b) == Access::kRootId) {
                if (!access_) access_ = new (std::nothrow) Access(*this);
                if (access_) return access_->answer(window_, a, b);
            }
            break;
        default: break;
    }
    return DefWindowProcW(window_, m, a, b);
}

} // namespace showme
