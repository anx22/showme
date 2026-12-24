#include "core/settings.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include "core/format.h"

namespace showme {

namespace {

constexpr wchar_t kSection[] = L"ShowMe";
constexpr wchar_t kRun[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
// Hier vermerkt Windows, wenn der Eintrag im Task-Manager abgeschaltet wurde: erstes Byte ungerade.
constexpr wchar_t kApproved[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

struct Field { const wchar_t* key; float Thresholds::*value; float low, high; };
constexpr Field kFields[] = {
    {L"VramProzent", &Thresholds::vramPercent, 50, 100},
    {L"CommitProzent", &Thresholds::commitPercent, 50, 100},
    {L"GpuTemperatur", &Thresholds::gpuHotC, 50, 110},
    {L"LatenzSsdMs", &Thresholds::diskLatencySsdMs, 1, 10000},
    {L"LatenzHddMs", &Thresholds::diskLatencyHddMs, 1, 10000},
    {L"NetzProzent", &Thresholds::netPercent, 10, 100},
    {L"InternetLadenMbit", &Thresholds::internetDownMbit, 0, 100000},
    {L"InternetSendenMbit", &Thresholds::internetUpMbit, 0, 100000}};

void besideExe(wchar_t (&path)[MAX_PATH]) {
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) { path[0] = 0; return; }
    if (wchar_t* slash = wcsrchr(path, L'\\')) slash[1] = 0;
    if (wcscat_s(path, L"ShowMe.ini")) path[0] = 0;
}

void inProfile(wchar_t (&path)[MAX_PATH], bool create) {
    wchar_t base[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH - 24) { path[0] = 0; return; }
    swprintf_s(path, L"%s\\ShowMe", base);
    if (create) CreateDirectoryW(path, nullptr);
    wcscat_s(path, L"\\ShowMe.ini");
}

} // namespace

bool Settings::load() {
    // Liegen beide Dateien vor, gilt die neuere: neben der EXE darf vielleicht nicht geschrieben werden.
    wchar_t path[MAX_PATH], other[MAX_PATH];
    besideExe(path);
    inProfile(other, false);
    WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
    const bool here = path[0] && GetFileAttributesExW(path, GetFileExInfoStandard, &a);
    const bool there = other[0] && GetFileAttributesExW(other, GetFileExInfoStandard, &b);
    if (!here && !there) return false;
    if (!here || (there && CompareFileTime(&b.ftLastWriteTime, &a.ftLastWriteTime) > 0)) wcscpy_s(path, other);
    appIcon = std::clamp(static_cast<int>(GetPrivateProfileIntW(kSection, L"AppIcon", 0, path)), 0, 3);
    vendorAlways = GetPrivateProfileIntW(kSection, L"NvidiaImmer", 0, path) != 0;
    notify = GetPrivateProfileIntW(kSection, L"Meldungen", 1, path) != 0;
    extraIcons = GetPrivateProfileIntW(kSection, L"WeitereSymbole", 0, path) & 0x7F;
    language = std::clamp(static_cast<int>(GetPrivateProfileIntW(kSection, L"Sprache", 0, path)), 0, 2);
    for (const Field& f : kFields) {
        wchar_t text[32];
        if (!GetPrivateProfileStringW(kSection, f.key, L"", text, static_cast<DWORD>(std::size(text)), path)) continue;
        wchar_t* end = nullptr;
        const float v = wcstof(text, &end);
        if (end != text && v >= f.low && v <= f.high) limits.*f.value = v;
    }
    return true;
}

bool Settings::save() const {
    wchar_t text[1024];
    int n = swprintf_s(text, L"[%s]\r\nAppIcon=%d\r\nNvidiaImmer=%d\r\nMeldungen=%d\r\nWeitereSymbole=%u\r\nSprache=%d\r\n", kSection, appIcon, vendorAlways, notify, extraIcons, language);
    for (const Field& f : kFields) n += swprintf_s(text + n, std::size(text) - static_cast<size_t>(n), L"%s=%g\r\n", f.key, static_cast<double>(limits.*f.value));
    wchar_t path[MAX_PATH];
    for (int place = 0; place < 2; ++place) {
        if (place == 0) besideExe(path); else inProfile(path, true);
        if (!path[0]) continue;
        // Erst daneben schreiben, dann tauschen: Bei einem Absturz bleibt die alte Datei vollständig.
        wchar_t fresh[MAX_PATH + 8];
        swprintf_s(fresh, L"%s.neu", path);
        const HANDLE file = CreateFileW(fresh, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        DWORD done = 0;
        const DWORD bytes = static_cast<DWORD>(n) * sizeof(wchar_t);
        const wchar_t mark = 0xFEFF;
        DWORD head = 0;
        const bool ok = WriteFile(file, &mark, 2, &head, nullptr) && WriteFile(file, text, bytes, &done, nullptr) && done == bytes;
        CloseHandle(file);
        if (ok && MoveFileExW(fresh, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(fresh);
    }
    return false;
}

void Settings::applyLanguage() const {
    english = language == 2 || (language == 0 && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_GERMAN);
}

bool autostartEnabled() {
    wchar_t value[MAX_PATH + 8], exe[MAX_PATH], wanted[MAX_PATH + 8];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRun, kSection, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS) return false;
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    swprintf_s(wanted, L"\"%s\"", exe);
    if (_wcsicmp(value, wanted) != 0) return false;
    uint8_t mark[32]{};
    bytes = sizeof(mark);
    return RegGetValueW(HKEY_CURRENT_USER, kApproved, kSection, RRF_RT_REG_BINARY, nullptr, mark, &bytes) != ERROR_SUCCESS || !(mark[0] & 1);
}

bool autostartTargetGone(const wchar_t* command) {
    wchar_t path[MAX_PATH];
    if (command[0] != L'"' || wcslen(command) < 3 || wcslen(command) >= MAX_PATH) return false;
    wcscpy_s(path, command + 1);
    wchar_t* const end = wcschr(path, L'"');
    if (!end || end[1]) return false;
    *end = 0;
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) return false;
    // Nur wenn das Laufwerk da ist: Eine abgezogene Platte oder ein Netzpfad kommt wieder.
    if (path[1] != L':' || path[2] != L'\\') return false;
    path[3] = 0;
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

void repairAutostart() {
    wchar_t value[MAX_PATH + 8], exe[MAX_PATH];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRun, kSection, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS || !autostartTargetGone(value)) return;
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!n || n == MAX_PATH) return;
    const int length = swprintf_s(value, L"\"%s\"", exe);
    RegSetKeyValueW(HKEY_CURRENT_USER, kRun, kSection, REG_SZ, value, static_cast<DWORD>((length + 1) * sizeof(wchar_t)));
}

bool setAutostart(bool on) {
    if (!on) {
        const LSTATUS r = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, kSection);
        return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
    }
    wchar_t exe[MAX_PATH], value[MAX_PATH + 8];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return false;
    const int n = swprintf_s(value, L"\"%s\"", exe);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, kApproved, kSection);  // eine frühere Abschaltung gilt nach diesem Klick nicht mehr
    return RegSetKeyValueW(HKEY_CURRENT_USER, kRun, kSection, REG_SZ, value, static_cast<DWORD>((n + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

float& stepValue(Settings& s, Step which) {
    switch (which) {
        case Step::InternetDown: return s.limits.internetDownMbit;
        case Step::InternetUp: return s.limits.internetUpMbit;
        case Step::Vram: return s.limits.vramPercent;
        case Step::Commit: return s.limits.commitPercent;
        default: return s.limits.gpuHotC;
    }
}

float stepped(Step which, float now, int direction) {
    if (which == Step::InternetDown || which == Step::InternetUp) {
        constexpr float k[] = {0, 5, 10, 20, 25, 30, 40, 50, 75, 100, 150, 200, 250, 300, 400, 500, 600, 750, 1000, 1500, 2000, 2500, 5000, 10000};
        if (direction > 0) { for (float v : k) if (v > now) return v; return now; }
        for (int i = static_cast<int>(std::size(k)) - 1; i >= 0; --i) if (k[i] < now) return k[i];
        return now;
    }
    const float low = which == Step::GpuHot ? 60.f : 70.f, high = which == Step::GpuHot ? 95.f : 99.f;
    return std::clamp(now + static_cast<float>(direction), low, high);
}

} // namespace showme
