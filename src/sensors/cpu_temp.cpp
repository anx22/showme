#include "sensors/cpu_temp.h"
#include <intrin.h>
#include <cstring>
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

// Kennung eines Standes: Der Linker trägt hier wegen /Brepro eine Prüfsumme des Inhalts ein. 0 = nicht lesbar.
DWORD stampOf(const wchar_t* path) {
    const Handle file(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    BYTE head[1024];
    DWORD got = 0;
    if (!file || !ReadFile(file.get(), head, sizeof(head), &got, nullptr) || got != sizeof(head)) return 0;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(head);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > static_cast<LONG>(sizeof(head) - sizeof(IMAGE_NT_HEADERS64))) return 0;
    return reinterpret_cast<const IMAGE_NT_HEADERS64*>(head + dos->e_lfanew)->FileHeader.TimeDateStamp;
}

bool outdated() {
    wchar_t folder[MAX_PATH], exe[MAX_PATH];
    const DWORD installed = cpuTempPaths(folder, exe) ? stampOf(exe) : 0;
    const auto* self = reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
    return installed && installed != reinterpret_cast<const IMAGE_NT_HEADERS64*>(self + reinterpret_cast<const IMAGE_DOS_HEADER*>(self)->e_lfanew)->FileHeader.TimeDateStamp;
}

} // namespace

bool cpuTempPaths(wchar_t (&folder)[MAX_PATH], wchar_t (&exe)[MAX_PATH]) {
    DWORD bytes = sizeof(folder);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion", L"ProgramFilesDir", RRF_RT_REG_SZ, nullptr, folder, &bytes) != ERROR_SUCCESS) return false;
    if (wcslen(folder) > MAX_PATH - 60) return false;
    wcscat_s(folder, L"\\Show Me Temperatur");
    swprintf_s(exe, L"%s\\ShowMeTemperatur.exe", folder);
    return true;
}

Handle holdOwnExe(wchar_t (&path)[MAX_PATH]) {
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n == MAX_PATH) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return {}; }
    return Handle(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
}

DWORD copyExactly(HANDLE source, const wchar_t* target) {
    LARGE_INTEGER size{}, start{};
    if (!GetFileSizeEx(source, &size) || !SetFilePointerEx(source, start, nullptr, FILE_BEGIN)) return GetLastError();
    if (size.QuadPart <= 0 || size.QuadPart > 64 << 20) return ERROR_BAD_LENGTH;
    const DWORD bytes = static_cast<DWORD>(size.QuadPart);
    BYTE* const data = static_cast<BYTE*>(VirtualAlloc(nullptr, 2 * static_cast<SIZE_T>(bytes), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!data) return GetLastError();
    BYTE* const check = data + bytes;
    DWORD got = 0, error = NO_ERROR;
    {
        const Handle out(CreateFileW(target, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!out || !ReadFile(source, data, bytes, &got, nullptr) || (got == bytes && (!WriteFile(out.get(), data, bytes, &got, nullptr) || !FlushFileBuffers(out.get()) ||
            !SetFilePointerEx(out.get(), start, nullptr, FILE_BEGIN) || !ReadFile(out.get(), check, bytes, &got, nullptr)))) error = GetLastError();
        else if (got != bytes || memcmp(data, check, bytes) != 0) error = ERROR_CRC;
    }
    VirtualFree(data, 0, MEM_RELEASE);
    return error;
}

TempSetting cpuTempSetting() {
    if (serviceExists(L"SYSTEM\\CurrentControlSet\\Services\\ShowMeTemperatur")) return outdated() ? TempSetting::Outdated : TempSetting::On;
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
            case TempSetting::On: case TempSetting::Outdated: s.cpu.temperature = Avail::Failed; break;
            case TempSetting::Off: s.cpu.temperature = Avail::Off; break;
            case TempSetting::NoPawnIo: s.cpu.temperature = Avail::NoDriver; break;
            default: s.cpu.temperature = Avail::Unsupported; break;
        }
    }
    s.at(Metric::CpuTemp) = v;
}

} // namespace showme
