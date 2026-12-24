// Show Me: Programmstart, Tray-Icon und Systemereignisse. Alles Weitere liegt in Sampler und Flyout.
#include <windows.h>
#include <dbt.h>
#include <objbase.h>
#include <shellapi.h>
#include <strsafe.h>
#include <windowsx.h>
#include <algorithm>
#include <iterator>
#include "app/flyout.h"
#include "sensors/cpu_temp.h"
#include "sensors/nvidia.h"
#include "ui/resource.h"
#include "ui/tray_icon.h"

namespace showme {

namespace {

constexpr wchar_t kClass[] = L"ShowMe.Tray";
constexpr UINT kSampled = WM_APP + 1, kTray = WM_APP + 2, kCommand = WM_APP + 3, kTempDone = WM_APP + 4;
constexpr UINT kMain = 1;  // Tray-Kennung des Hauptsymbols; weitere: 10 + Resource
enum Menu : UINT { kOpen = 1, kSettings, kAuto, kPause, kQuit };

class App final : public Flyout::Host {
public:
    App() : sampler_(settings_.limits), flyout_(*this, sampler_, settings_) {}

    int run(int command) {
        const bool first = !settings_.load();
        settings_.applyLanguage();
        sampler_.configure(settings_.limits);
        sampler_.setVendorAlways(settings_.vendorAlways);
        WNDCLASSEXW c{sizeof(c)};
        c.lpfnWndProc = procedure;
        c.hInstance = GetModuleHandleW(nullptr);
        c.lpszClassName = kClass;
        RegisterClassExW(&c);
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        // Ein echtes, nie gezeigtes Fenster: nur so kommen Rundrufe des Systems an.
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, L"Show Me", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, this);
        if (!window_) return 1;
        const HPOWERNOTIFY power = RegisterPowerSettingNotification(window_, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
        repairAutostart();
        updateTray(true);
        if (!sampler_.start(window_, kSampled)) { removeTray(); return 2; }
        // Windows 11 versteckt neue Symbole. Beim allerersten Start zeigt sich Show Me deshalb einmal von selbst;
        // die angelegte Datei merkt sich das, damit der Autostart still bleibt.
        const bool greet = first && (settings_.save() || !autostartEnabled());
        if (command == kSettings) flyout_.open(Page::Settings);
        else if (greet) flyout_.greet();
        else if (command == kOpen) flyout_.open(Page::Quick);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
        flyout_.close();
        removeTray();
        sampler_.stop();
        if (power) UnregisterPowerSettingNotification(power);
        return 0;
    }

    void settingsChanged() override {
        sampler_.configure(settings_.limits);
        sampler_.setVendorAlways(settings_.vendorAlways);
        settings_.save();
        updateTray(false);
    }
    void autostartToggled() override { setAutostart(!autostartEnabled()); }
    // Dienst einrichten oder entfernen. Windows fragt nach Adminrechten; bis zur Antwort wartet ein eigener Faden.
    void cpuTempToggled(bool renew) override {
        const TempSetting now = cpuTempSetting();
        const bool on = now == TempSetting::On || now == TempSetting::Outdated;
        if (tempBusy_ || (!on && now != TempSetting::Off)) return;
        tempOff_ = on && !renew;
        const Handle worker(CreateThread(nullptr, 0, changeTemp, this, 0, nullptr));
        tempBusy_ = static_cast<bool>(worker);
    }
    RECT anchor() override {
        RECT r{};
        const NOTIFYICONIDENTIFIER id{sizeof(id), window_, kMain, GUID_NULL};
        if (FAILED(Shell_NotifyIconGetRect(&id, &r))) r = {};
        return r;
    }

private:
    struct Told { Rule rule; uint64_t device; int64_t since; ULONGLONG at; };
    struct Slot { TrayPicture shown; HICON icon = nullptr; bool added = false; };

    static LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM a, LPARAM b) {
        if (m == WM_NCCREATE) SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams));
        App* const self = reinterpret_cast<App*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (self && m != WM_NCCREATE) { self->window_ = w; return self->handle(m, a, b); }
        return DefWindowProcW(w, m, a, b);
    }

    LRESULT handle(UINT m, WPARAM a, LPARAM b) {
        if (m == taskbarCreated_ && m) {
            // Der Explorer wurde neu gestartet und hat alle Symbole vergessen.
            for (Slot& s : slot_) s.added = false;
            updateTray(true);
            return 0;
        }
        switch (m) {
            case kSampled:
                updateTray(false);
                if (flyout_.isOpen()) { flyout_.refresh(); trimIn_ = 6; }
                // Kurz nach dem Schließen enden auch die Hilfsfäden von Direct2D; dann noch einmal aufräumen.
                else if (trimIn_ > 0 && !--trimIn_) Flyout::releaseHeapCaches();
                return 0;
            case kTray: tray(LOWORD(b), GET_X_LPARAM(a), GET_Y_LPARAM(a)); return 0;
            case kCommand: command(static_cast<UINT>(a)); return 0;
            case kTempDone:
                tempBusy_ = false;
                flyout_.open(Page::Settings);  // zeigt den neuen Zustand
                if (a != NO_ERROR && a != ERROR_CANCELLED) {
                    Text t;
                    t.add(tempOff_ ? tr(L"Die CPU-Temperatur ließ sich nicht ausschalten.", L"The CPU temperature could not be switched off.")
                                   : tr(L"Die CPU-Temperatur ließ sich nicht einschalten.", L"The CPU temperature could not be switched on."))
                        .add(tr(L" Windows meldet Fehler ", L" Windows reports error ")).number(static_cast<double>(a), 0).add(L".");
                    MessageBoxW(window_, t.c_str(), L"Show Me", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
                }
                return 0;
            case WM_POWERBROADCAST:
                if (a == PBT_APMSUSPEND) sampler_.setSuspended(true);
                else if (a == PBT_APMRESUMEAUTOMATIC || a == PBT_APMRESUMESUSPEND) sampler_.setSuspended(false);
                else if (a == PBT_POWERSETTINGCHANGE) {
                    const auto* p = reinterpret_cast<const POWERBROADCAST_SETTING*>(b);
                    if (p->PowerSetting == GUID_CONSOLE_DISPLAY_STATE && p->DataLength >= sizeof(DWORD)) sampler_.setDisplayOff(*reinterpret_cast<const DWORD*>(p->Data) == 0);
                }
                return TRUE;
            case WM_DEVICECHANGE:
                if (a == DBT_DEVNODES_CHANGED) sampler_.devicesChanged();
                return TRUE;
            case WM_SETTINGCHANGE: case WM_DISPLAYCHANGE: case WM_DPICHANGED: case WM_THEMECHANGED: updateTray(false); return 0;
            case WM_ENDSESSION: if (a) removeTray(); return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            default: return DefWindowProcW(window_, m, a, b);
        }
    }

    void command(UINT id) {
        switch (id) {
            case kOpen: flyout_.open(Page::Quick); break;
            case kSettings: flyout_.open(Page::Settings); break;
            case kAuto: autostartToggled(); break;
            case kPause:
                sampler_.setPaused(!sampler_.paused());
                updateTray(false);
                flyout_.refresh();
                break;
            case kQuit: DestroyWindow(window_); break;
            default: break;
        }
    }

    void tray(UINT event, int x, int y) {
        switch (event) {
            case NIN_BALLOONUSERCLICK: flyout_.open(Page::Quick); break;
            case NIN_SELECT: case NIN_KEYSELECT: {
                // Die Eingabetaste meldet sich zweimal, die Leertaste einmal.
                const ULONGLONG now = GetTickCount64();
                if (event == NIN_KEYSELECT && now - keyAt_ < 400) break;
                if (event == NIN_KEYSELECT) keyAt_ = now;
                // Der Klick aufs Icon hat das offene Fenster gerade schon durch Fokusverlust geschlossen.
                const bool justClosed = GetTickCount64() - flyout_.closedByFocusAt() < 400;
                if (flyout_.isOpen()) flyout_.close(); else if (!justClosed || event == NIN_KEYSELECT) flyout_.open(Page::Quick);
                break;
            }
            case WM_CONTEXTMENU: menu(x, y); break;
            case WM_MOUSEMOVE: tooltip(); break;
            default: break;
        }
    }

    void menu(int x, int y) {
        flyout_.close();
        const HMENU m = CreatePopupMenu();
        if (!m) return;
        AppendMenuW(m, MF_STRING, kOpen, tr(L"Übersicht öffnen", L"Open overview"));
        AppendMenuW(m, MF_STRING, kSettings, tr(L"Einstellungen", L"Settings"));
        AppendMenuW(m, MF_STRING | (autostartEnabled() ? MF_CHECKED : 0), kAuto, tr(L"Mit Windows starten", L"Start with Windows"));
        AppendMenuW(m, MF_STRING | (sampler_.paused() ? MF_CHECKED : 0), kPause, tr(L"Messung anhalten", L"Pause measuring"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, kQuit, tr(L"Beenden", L"Quit"));
        SetMenuDefaultItem(m, kOpen, FALSE);
        SetForegroundWindow(window_);
        const UINT id = static_cast<UINT>(TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, x, y, window_, nullptr));
        PostMessageW(window_, WM_NULL, 0, 0);
        DestroyMenu(m);
        if (id) PostMessageW(window_, kCommand, id, 0);
    }

    static DWORD WINAPI changeTemp(void* p) {
        App* const self = static_cast<App*>(p);
        const HWND window = self->window_;
        wchar_t exe[MAX_PATH];
        SHELLEXECUTEINFOW e{sizeof(e)};
        e.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        e.lpVerb = L"runas";
        e.lpFile = exe;
        e.lpParameters = self->tempOff_ ? kTempRemove : kTempInstall;
        // Offen halten, bis die Einrichtung fertig ist
        const Handle held = holdOwnExe(exe);
        DWORD result = held ? NO_ERROR : GetLastError();
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        if (held) {
            if (ShellExecuteExW(&e) && e.hProcess) {
                WaitForSingleObject(e.hProcess, INFINITE);
                GetExitCodeProcess(e.hProcess, &result);
                CloseHandle(e.hProcess);
            } else {
                result = GetLastError();
            }
        }
        if (com) CoUninitialize();
        PostMessageW(window, kTempDone, result, 0);
        return 0;
    }

    // --- Symbole -------------------------------------------------------------------------------
    NOTIFYICONDATAW base(UINT id) const {
        NOTIFYICONDATAW d{sizeof(d)};
        d.hWnd = window_;
        d.uID = id;
        d.uVersion = NOTIFYICON_VERSION_4;
        return d;
    }

    void updateTray(bool add) {
        const HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
        const int size = GetSystemMetricsForDpi(SM_CXSMICON, bar ? GetDpiForWindow(bar) : GetDpiForSystem());
        const Theme theme = taskbarIsLight() ? kLight : kDark;
        Resource main = Resource::Cpu;
        float load[kResources];
        TrayState state = TrayState::Normal;
        Resource cause = Resource::Count;
        Finding alarm{}, second{};
        sampler_.read([&](const Snapshot& s, const History& h, const Analyzer& a, const ProcessScanner&) {
            const Diagnosis& d = a.current();
            if (h.newest() >= 0) main = dominant_.update(s, h, d, settings_.limits);
            for (int i = 0; i < kResources; ++i) load[i] = h.newest() < 0 ? kMissing : trayLoad(s, h, static_cast<Resource>(i), settings_.limits);
            if (d.finding.severity != Severity::None) { cause = causeOf(d.finding.rule); alarm = d.finding; second = d.second; }
        });
        if (alarm.severity == Severity::Warning) state = TrayState::Warning;
        if (alarm.severity == Severity::Critical) state = TrayState::Critical;
        if (sampler_.paused()) state = TrayState::Paused;

        auto stateOf = [&](Resource r) {
            if (state == TrayState::Paused) return state;
            if (!has(load[static_cast<int>(r)])) return TrayState::Missing;
            return r == cause ? state : TrayState::Normal;
        };
        show(slot_[kResources], kMain, size, main, load[static_cast<int>(main)], stateOf(main), theme, add);
        for (int i = 0; i < kResources; ++i) {
            const Resource r = static_cast<Resource>(i);
            if (settings_.extraIcons >> i & 1) show(slot_[i], 10 + static_cast<UINT>(i), size, r, load[i], stateOf(r), theme, add);
            else remove(slot_[i], 10 + static_cast<UINT>(i));
        }
        for (const Finding& f : {alarm, second}) if (f.severity == Severity::Critical && settings_.notify && state != TrayState::Paused) notify(f);
    }

    void show(Slot& s, UINT id, int size, Resource r, float percent, TrayState state, const Theme& theme, bool force) {
        TrayPicture& next = scratch_;
        next.draw(size, r, percent, state, theme);
        const bool same = next.size == s.shown.size && std::equal(next.pixel, next.pixel + next.size * next.size, s.shown.pixel);
        if (s.added && same && !force) return;
        const HICON icon = next.icon();
        if (!icon) return;
        NOTIFYICONDATAW d = base(id);
        d.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        d.uCallbackMessage = kTray;
        d.hIcon = icon;
        StringCchCopyW(d.szTip, std::size(d.szTip), L"Show Me");
        if (s.added) {
            d.uFlags = NIF_ICON;
            if (!Shell_NotifyIconW(NIM_MODIFY, &d)) s.added = false;
        }
        if (!s.added) {
            d.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
            // TaskbarCreated kommt auch, wenn sich nur die Skalierung ändert und das alte Symbol noch steht.
            Shell_NotifyIconW(NIM_DELETE, &d);
            // Beim Anmelden kann die Taskleiste noch fehlen; dann folgt TaskbarCreated oder die nächste Messung.
            s.added = Shell_NotifyIconW(NIM_ADD, &d) != FALSE;
            if (s.added) Shell_NotifyIconW(NIM_SETVERSION, &d);
        }
        if (s.icon) DestroyIcon(s.icon);
        s.icon = icon;
        s.shown = next;
    }

    void remove(Slot& s, UINT id) {
        if (s.added) { NOTIFYICONDATAW d = base(id); Shell_NotifyIconW(NIM_DELETE, &d); }
        if (s.icon) DestroyIcon(s.icon);
        s.icon = nullptr;
        s.added = false;
        s.shown.size = 0;
    }
    void removeTray() {
        for (int i = 0; i < kResources; ++i) remove(slot_[i], 10 + static_cast<UINT>(i));
        remove(slot_[kResources], kMain);
    }

    // Der Text entsteht erst, wenn der Zeiger über dem Icon steht, höchstens einmal je Sekunde.
    void tooltip() {
        const ULONGLONG now = GetTickCount64();
        if (now - tipAt_ < 1000) return;
        tipAt_ = now;
        Text title, values;
        sampler_.read([&](const Snapshot& s, const History& h, const Analyzer& a, const ProcessScanner&) {
            if (sampler_.paused()) title.add(tr(L"Messung angehalten", L"Measuring paused")); else if (h.newest() < 0) title.add(tr(L"Messung startet", L"Measuring starts")); else title = headline(s, a.current());
            auto part = [&](const wchar_t* name, float v) { if (has(v)) values.add(values.size() ? L", " : L"").add(name).add(L" ").percent(v).add(L" %"); };
            part(L"CPU", trayLoad(s, h, Resource::Cpu, settings_.limits));
            part(L"GPU", trayLoad(s, h, Resource::Gpu, settings_.limits));
            part(L"RAM", trayLoad(s, h, Resource::Ram, settings_.limits));
            part(L"VRAM", trayLoad(s, h, Resource::Vram, settings_.limits));
        });
        for (int i = 0; i <= kResources; ++i) {
            if (!slot_[i].added) continue;
            NOTIFYICONDATAW d = base(i == kResources ? kMain : 10 + static_cast<UINT>(i));
            d.uFlags = NIF_TIP | NIF_SHOWTIP;
            StringCchPrintfW(d.szTip, std::size(d.szTip), L"%s\n%s", title.c_str(), values.c_str());
            Shell_NotifyIconW(NIM_MODIFY, &d);
        }
    }

    // Eine Meldung je Regel und Gerät, dieselbe frühestens nach zehn Minuten wieder.
    void notify(const Finding& f) {
        const ULONGLONG now = GetTickCount64();
        // Beginnt ein Befund neu, etwa nach Standby, meldet er sich frühestens nach zehn Minuten wieder.
        // Ein Laufwerksdefekt geht nicht vorbei: höchstens einmal am Tag, auch nach dem Umstecken.
        const ULONGLONG quiet = f.rule == Rule::DiskFailing ? 86400000 : 600000;
        uint64_t device = 0;
        Text title;
        sampler_.read([&](const Snapshot& s, const History&, const Analyzer&, const ProcessScanner&) {
            if (f.device >= 0) device = f.rule == Rule::NetErrors ? static_cast<uint64_t>(f.device) : s.disk[f.device].id;
            title = headline(s, f);
        });
        Told* told = std::find_if(std::begin(told_), std::end(told_), [&](const Told& x) { return x.at && x.rule == f.rule && x.device == device; });
        if (told == std::end(told_)) told = std::min_element(std::begin(told_), std::end(told_), [](const Told& x, const Told& y) { return x.at < y.at; });
        else if (f.since == told->since || now - told->at < quiet) return;
        if (!slot_[kResources].added) return;
        // Bei Vollbild oder Präsentation verwirft Windows Meldungen. Dann wartet sie, bis sie jemand sehen kann.
        QUERY_USER_NOTIFICATION_STATE user = QUNS_ACCEPTS_NOTIFICATIONS;
        if (SUCCEEDED(SHQueryUserNotificationState(&user)) && user != QUNS_ACCEPTS_NOTIFICATIONS && user != QUNS_APP) return;
        NOTIFYICONDATAW d = base(kMain);
        d.uFlags = NIF_INFO;
        d.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
        const int px = GetSystemMetrics(SM_CXICON);
        d.hBalloonIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_CHIP + settings_.appIcon), IMAGE_ICON, px, px, 0));
        StringCchCopyW(d.szInfoTitle, std::size(d.szInfoTitle), title.c_str());
        StringCchCopyW(d.szInfo, std::size(d.szInfo), tr(L"Klicken zeigt Ursache und Folge.", L"Click to see cause and effect."));
        if (Shell_NotifyIconW(NIM_MODIFY, &d)) *told = {f.rule, device, f.since, now};
        if (d.hBalloonIcon) DestroyIcon(d.hBalloonIcon);
    }

    Settings settings_;
    Sampler sampler_;
    Flyout flyout_;
    HWND window_ = nullptr;
    UINT taskbarCreated_ = 0;
    Dominant dominant_;
    Slot slot_[kResources + 1];
    TrayPicture scratch_;
    ULONGLONG tipAt_ = 0, keyAt_ = 0;
    int trimIn_ = 0;
    Told told_[16]{};
    bool tempBusy_ = false, tempOff_ = false;
};

} // namespace
} // namespace showme

// ShowMe.exe [--open | --settings | --exit]. Läuft das Programm schon, geht der Wunsch an die laufende Instanz.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    using namespace showme;
    if (const int helper = nvidiaHelperMain(__argc, __wargv); helper >= 0) return helper;
    if (const int service = cpuTempMain(__argc, __wargv, IDR_PAWNIO_MODULE); service >= 0) return service;
    UINT wish = 0;
    bool quit = false;
    for (int i = 1; i < __argc; ++i) {
        if (!wcscmp(__wargv[i], L"--open")) wish = kOpen;
        if (!wcscmp(__wargv[i], L"--settings")) wish = kSettings;
        if (!wcscmp(__wargv[i], L"--exit")) quit = true;
    }
    const HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\ShowMe.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (const HWND other = FindWindowW(kClass, nullptr)) {
            DWORD process = 0;
            GetWindowThreadProcessId(other, &process);
            AllowSetForegroundWindow(process);
            PostMessageW(other, kCommand, quit ? kQuit : wish ? wish : kOpen, 0);
        }
        return 0;
    }
    if (quit) return 0;
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    // Rund 700 KB Verläufe und Bilder: auf dem Heap statt auf dem Stapel.
    const auto app = std::make_unique<App>();
    const int code = app->run(static_cast<int>(wish));
    CoUninitialize();
    CloseHandle(single);
    return code;
}
