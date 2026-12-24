#include "sensors/sampler.h"
#include <algorithm>

namespace showme {

Sampler::Sampler(const Thresholds& t) : analyzer_(t), pending_(t) {}

bool Sampler::start(HWND window, UINT message) {
    window_ = window;
    message_ = message;
    wake_ = Handle(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    origin_ = static_cast<int64_t>(GetTickCount64() / 1000) - 1;
    thread_ = Handle(CreateThread(nullptr, 128 << 10, threadMain, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
    return thread_ && wake_;
}

void Sampler::stop() {
    if (!thread_) return;
    quit_ = true;
    SetEvent(wake_.get());
    WaitForSingleObject(thread_.get(), 5000);
    thread_.reset();
    gpu_.vendorStop();
}

void Sampler::setVisible(bool v) { if (visible_ != v) { visible_ = v; SetEvent(wake_.get()); } }
void Sampler::setPaused(bool v) { if (paused_ != v) { paused_ = v; InterlockedExchange(&rebase_, 1); SetEvent(wake_.get()); } }
void Sampler::setDisplayOff(bool v) { if (displayOff_ != v) { displayOff_ = v; SetEvent(wake_.get()); } }
void Sampler::setSuspended(bool v) { if (suspended_ != v) { suspended_ = v; InterlockedExchange(&rebase_, 1); SetEvent(wake_.get()); } }
void Sampler::setVendorAlways(bool v) { vendorAlways_ = v; }
void Sampler::devicesChanged() { InterlockedExchange(&devicesChanged_, 1); }

void Sampler::configure(const Thresholds& t) {
    AcquireSRWLockExclusive(&lock_);
    pending_ = t;
    ReleaseSRWLockExclusive(&lock_);
    InterlockedExchange(&reconfigure_, 1);
}

int Sampler::interval() const {
    if (paused_ || suspended_) return 0;
    if (visible_) return 1;
    return displayOff_ ? 10 : 2;
}

DWORD WINAPI Sampler::threadMain(void* self) {
    static_cast<Sampler*>(self)->run();
    return 0;
}

void Sampler::run() {
    // Bei voller Fremdlast käme der Thread sonst erst nach bis zu einer Sekunde an die Reihe. Je Messung rechnet er nur etwa 2 ms.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    cpu_.init(work_.cpu);
    network_.init();
    const Handle timer(CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
    const HANDLE waits[] = {wake_.get(), timer.get()};
    while (!quit_) {
        const int seconds = interval();
        if (seconds) {
            measure();
            LARGE_INTEGER due;
            // Auf Sekundengrenzen ausrichten, damit jede Messung genau eine Rasterstelle trifft.
            const ULONGLONG now = GetTickCount64();
            due.QuadPart = -static_cast<LONGLONG>((static_cast<ULONGLONG>(seconds) * 1000 - now % 1000) * 10000);
            // Windows darf den Zeitpunkt mit anderen Weckvorgängen zusammenlegen.
            SetWaitableTimerEx(timer.get(), &due, 0, nullptr, nullptr, nullptr, visible_ ? 40 : 400);
        } else {
            CancelWaitableTimer(timer.get());
            processes_.release();
            gpu_.vendorStop();
            temperature_.release();
        }
        WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    }
}

void Sampler::measure() {
    const int64_t slot = static_cast<int64_t>(GetTickCount64() / 1000) - origin_;
    if (slot <= lastSlot_) return;
    const bool visible = visible_;
    const bool fresh = InterlockedExchange(&rebase_, 0) != 0;
    if (fresh) {
        cpu_.rebase(); memory_.rebase(); gpu_.rebase(); disk_.rebase(); network_.rebase();
    }
    if (InterlockedExchange(&devicesChanged_, 0)) disk_.requestScan();

    // NVML läuft bei offenem Fenster, auf Wunsch dauerhaft oder für 20 s, um Drosselung zu belegen.
    if (analyzer_.current().wantsGpuProof && slot >= vendorIdleFrom_ + 120 && slot > vendorUntil_) vendorUntil_ = slot + 20;
    const bool vendor = visible || vendorAlways_ || slot <= vendorUntil_ ||
                        analyzer_.active(Rule::GpuThermal) || analyzer_.active(Rule::GpuHardware) || analyzer_.active(Rule::GpuUnclear);
    if (vendor && !gpu_.vendorWanted()) gpu_.vendorStart();
    if (!vendor && gpu_.vendorWanted()) { gpu_.vendorStop(); vendorIdleFrom_ = slot; }

    gpu_.vendorPace(visible ? 1000 : displayOff_ ? 5000 : 2000);

    work_.clear();
    work_.slot = slot;
    cpu_.sample(work_);
    if (visible) temperature_.sample(work_); else { temperature_.release(); work_.cpu.temperature = Avail::OnDemand; }
    memory_.sample(work_);
    gpu_.sample(work_, visible);
    disk_.sample(work_);
    network_.sample(work_);
    cpu_.samplePower(work_);  // wartet im Windows-Treiber oft 10 bis 100 ms, deshalb nach allen anderen
    if (visible) DiskSensor::sampleFreeSpace(work_);
    // Nähert sich ein Laufwerk seiner Grenze, wird auch im Hintergrund öfter nachgesehen.
    // Anhaltende Arbeit kann ein Laufwerk in wenigen Minuten von kühl auf heiß bringen.
    bool watch = visible || DiskSensor::nearlyHot(work_);
    for (int d = 0; d < work_.diskCount; ++d) watch |= history_.window(idx(d, DiskMetric::Active), 30).mean > 50;
    if (slot - lastHealth_ >= (watch ? 30 : 600)) { disk_.sampleHealth(work_); lastHealth_ = slot; }

    const int covers = lastSlot_ >= 0 && slot - lastSlot_ <= 12 ? static_cast<int>(slot - lastSlot_) : 1;
    lastSlot_ = slot;

    AcquireSRWLockExclusive(&lock_);
    if (InterlockedExchange(&reconfigure_, 0)) analyzer_.configure(pending_);
    const Moves moves(snapshot_, work_);
    history_.follow(moves);
    analyzer_.follow(moves);
    if (fresh) analyzer_.reset(slot);
    snapshot_ = work_;
    history_.push(slot, covers, work_.value);
    if (has(snapshot_.at(Metric::CpuTotal))) history_.pushCores(slot, covers, snapshot_.cpu.core, snapshot_.cpu.logical);
    analyzer_.update(snapshot_, history_);
    const bool finding = analyzer_.current().finding.severity != Severity::None;
    // Verursacher: bei offenem Fenster alle zwei Sekunden; bei einem Befund zwei schnelle Durchgänge, dann halbminütlich.
    if (visible || finding) {
        const int every = visible ? 2 : processPasses_ < 2 ? 1 : 30;
        if (slot - lastProcess_ >= every && processes_.scan(gpu_.luid())) { lastProcess_ = slot; ++processPasses_; }
    } else if (processPasses_) {
        processes_.release();
        processPasses_ = 0;
    }
    ReleaseSRWLockExclusive(&lock_);
    if (window_) PostMessageW(window_, message_, 0, 0);
}

} // namespace showme
