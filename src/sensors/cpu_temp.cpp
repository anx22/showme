#include "sensors/cpu_temp.h"
#include <intrin.h>
#include <cwchar>

namespace showme {

namespace {

constexpr ULONGLONG kFreshMs = 3500;

bool serviceExists(const wchar_t* key) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) return false;
    RegCloseKey(h);
    return true;
}

// AMD ab Zen (Familie 17h) bis Zen 5 (1Ah); 18h ist ein Lizenzbau eines anderen Herstellers.
bool supported() {
    static const bool yes = [] {
        int r[4];
        __cpuid(r, 0);
        if (r[1] != 0x68747541 || r[3] != 0x69746E65 || r[2] != 0x444D4163) return false;  // "AuthenticAMD"
        __cpuid(r, 1);
        const int family = (r[0] >> 8 & 15) + (r[0] >> 20 & 255);
        return family == 0x17 || family == 0x19 || family == 0x1A;
    }();
    return yes;
}

} // namespace

TempSetting cpuTempSetting() {
    if (serviceExists(L"SYSTEM\\CurrentControlSet\\Services\\ShowMeTemperatur")) return TempSetting::On;
    if (!supported()) return TempSetting::Unsupported;
    return serviceExists(L"SYSTEM\\CurrentControlSet\\Services\\PawnIO") ? TempSetting::Off : TempSetting::NoPawnIo;
}

float cpuTempFromRegister(uint32_t raw) {
    const float v = static_cast<float>(raw >> 21) * 0.125f;
    // Zwei Kennungen für den Messbereich, der bei -49 °C beginnt
    return raw & 0x80000 || (raw & 0x30000) == 0x30000 ? v - 49 : v;
}

float cpuTempOffset(const wchar_t* name) {
    auto is = [name](const wchar_t* part) { return wcsstr(name, part) != nullptr; };
    if (is(L"1600X") || is(L"1700X") || is(L"1800X")) return -20;
    if (is(L"Threadripper 19") || is(L"Threadripper 29")) return -27;
    return is(L"2700X") ? -10.f : 0.f;
}

void CpuTemperature::release() {
    if (shared_) UnmapViewOfFile(shared_);
    shared_ = nullptr;
    mapping_.reset();
}

bool CpuTemperature::latest(float& celsius, Avail& state) {
    const ULONGLONG now = GetTickCount64();
    if (!shared_) {
        mapping_ = Handle(OpenFileMappingW(FILE_MAP_READ, FALSE, name_));
        if (mapping_) shared_ = static_cast<const TempShared*>(MapViewOfFile(mapping_.get(), FILE_MAP_READ, 0, 0, sizeof(TempShared)));
        if (!shared_) { release(); return false; }
        openedAt_ = now;
    }
    state = Avail::Failed;
    if (shared_->version != kTempVersion) return true;
    for (int i = 0; i < 100; ++i) {
        const LONG before = ReadAcquire(&shared_->sequence);
        if (before & 1) { YieldProcessor(); continue; }
        const float v = shared_->celsius;
        const TempState got = shared_->state;
        const LONG64 stamp = shared_->stampMs;
        MemoryBarrier();
        if (shared_->sequence != before) continue;
        if (static_cast<LONG64>(now) - stamp > static_cast<LONG64>(kFreshMs)) {
            // Gerade erst geöffnet: Der Dienst bemerkt den Leser binnen einer Sekunde. Sonst neu öffnen, er kann ersetzt worden sein.
            if (now - openedAt_ <= kFreshMs) state = Avail::Pending; else release();
        } else if (got == TempState::NoDriver) {
            state = Avail::NoDriver;
        } else if (got == TempState::Ok && v > -50 && v < 150) {
            celsius = v;
            state = Avail::Ok;
        }
        return true;
    }
    return true;
}

void CpuTemperature::sample(Snapshot& s) {
    float v = kMissing;
    if (!latest(v, s.cpu.temperature)) {
        switch (cpuTempSetting()) {
            case TempSetting::On: s.cpu.temperature = Avail::Failed; break;
            case TempSetting::Off: s.cpu.temperature = Avail::Off; break;
            case TempSetting::NoPawnIo: s.cpu.temperature = Avail::NoDriver; break;
            default: s.cpu.temperature = Avail::Unsupported; break;
        }
    }
    s.at(Metric::CpuTemp) = v;
}

} // namespace showme
