// Das eine Fenster: Quick View, Detail View und Einstellungen. Es entsteht beim Öffnen und
// verschwindet beim Schließen samt Zeichenfläche, Schrift und Messdatenkopie.
#pragma once
#include <memory>
#include "core/settings.h"
#include "sensors/sampler.h"
#include "ui/view.h"

namespace showme {

class Access;

class Flyout {
public:
    struct Host {
        virtual void settingsChanged() = 0;
        virtual void autostartToggled() = 0;
        virtual void cpuTempToggled(bool renew) = 0;  // `renew`: Dienst durch den aktuellen Stand ersetzen. Fragt nach Adminrechten, das Fenster schließt dabei
        virtual RECT anchor() = 0;           // Rechteck des Tray-Icons, leer wenn unbekannt
    };

    Flyout(Host& host, Sampler& sampler, Settings& settings) : host_(host), sampler_(sampler), settings_(settings) {}
    ~Flyout() { close(); }

    bool open(Page page);
    void greet();                // Übersicht mit einem Hinweis zum Tray-Symbol, bis sie schließt
    void close();
    bool isOpen() const { return window_ != nullptr; }
    Page page() const { return state_.page; }
    ULONGLONG closedByFocusAt() const { return lostFocusAt_; }
    void refresh();                          // neue Messung: Daten holen und zeichnen
    void redraw();
    static void releaseHeapCaches();
    HWND window() const { return window_; }

    // Für UI Automation
    const Elements& elements() const { return elements_; }
    const ViewState& state() const { return state_; }
    float scale() const { return canvas_.scale(); }
    void invoke(int id);

private:
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void go(Page page, Resource r);
    void place();
    void paint();
    void copyData();
    void pointer(float x, float y);
    void key(WPARAM k);
    void moveFocus(int dx, int dy);
    void reveal();
    bool copyInfo() const;
    Thresholds before_;          // Grenzwerte vor dem Zurücksetzen
    void applyFrame();

    Host& host_;
    Sampler& sampler_;
    Settings& settings_;
    HWND window_ = nullptr;
    HICON icon_[2]{};
    Canvas canvas_;
    Theme theme_{};
    std::unique_ptr<ViewData> data_;
    Elements elements_;
    ViewState state_;
    Access* access_ = nullptr;
    int keyboardId_ = -1;
    int band_ = -1;
    bool tracking_ = false;
    ULONGLONG lostFocusAt_ = 0;
};

} // namespace showme
