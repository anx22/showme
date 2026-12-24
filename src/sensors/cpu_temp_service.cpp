// Der Dienst hinter der CPU-Temperatur und seine Einrichtung. Alles hier läuft mit erhöhten Rechten,
// deshalb: keine Eingaben von außen, keine fremden Bibliotheken, kein Schreibzugriff auf Hardware.
#include "sensors/cpu_temp.h"
#include "core/format.h"
#include "core/settings.h"
#include <winioctl.h>
#include <winternl.h>
#include <sddl.h>
#include <cstring>
#include <cwchar>

namespace showme {

namespace {

constexpr wchar_t kName[] = L"ShowMeTemperatur";
constexpr wchar_t kServe[] = L"--cpu-temp-service";

// Beschreibt, wer ein Objekt benutzen darf (SDDL).
class Access {
public:
    explicit Access(const wchar_t* sddl) { ok_ = ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &a_.lpSecurityDescriptor, nullptr) != FALSE; }
    ~Access() { if (a_.lpSecurityDescriptor) LocalFree(a_.lpSecurityDescriptor); }
    Access(const Access&) = delete;
    Access& operator=(const Access&) = delete;
    SECURITY_ATTRIBUTES* get() { return ok_ ? &a_ : nullptr; }
private:
    SECURITY_ATTRIBUTES a_{sizeof(a_), nullptr, FALSE};
    bool ok_ = false;
};

// ---- Messen ----------------------------------------------------------------------------------

class PawnIo final : public TempSource {
public:
    explicit PawnIo(int moduleResource) {
        const HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(moduleResource), RT_RCDATA);
        const HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        module_ = g ? LockResource(g) : nullptr;
        moduleSize_ = module_ ? SizeofResource(nullptr, r) : 0;
        wchar_t name[64]{};
        DWORD bytes = sizeof(name);
        RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, name, &bytes);
        offset_ = cpuTempOffset(name);
        // Dieselbe Sperre wie LibreHardwareMonitor und FanControl: Der Zugriff besteht aus zwei Schritten, die niemand
        // unterbrechen darf. Administratoren müssen sie öffnen können, auch wenn dieser Dienst sie zuerst anlegt.
        Access admins(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
        if (admins.get()) lock_ = Handle(CreateMutexW(admins.get(), FALSE, L"Global\\Access_PCI"));
        if (!lock_) lock_ = Handle(OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, L"Global\\Access_PCI"));
    }

    TempState read(float& celsius) override {
        if (!device_ && !open()) return state_;
        // Aufruf im Treiber: Funktionsname in 32 Byte, danach die Argumente
        struct { char function[32]; ULONG64 address; } in{"ioctl_read_smn", 0x00059800};  // THM_TCON_CUR_TMP
        ULONG64 out = 0;
        DWORD got = 0;
        const DWORD turn = WaitForSingleObject(lock_.get(), 100);
        bool ok = false;
        if (turn == WAIT_OBJECT_0 || turn == WAIT_ABANDONED) {
            ok = DeviceIoControl(device_.get(), kExecute, &in, sizeof(in), &out, sizeof(out), &got, nullptr) && got == sizeof(out);
            ReleaseMutex(lock_.get());
        }
        if (!ok) {
            if (++failures_ < 3) return TempState::Starting;
            fail(TempState::Failed);
            return state_;
        }
        failures_ = 0;
        celsius = cpuTempFromRegister(static_cast<uint32_t>(out)) + offset_;
        return TempState::Ok;
    }

    void rest() override { device_.reset(); failures_ = 0; retryAt_ = 0; }

private:
    static constexpr DWORD kLoad = CTL_CODE(41394u, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS);
    static constexpr DWORD kExecute = CTL_CODE(41394u, 0x841, METHOD_BUFFERED, FILE_ANY_ACCESS);

    void fail(TempState s) { device_.reset(); failures_ = 0; state_ = s; retryAt_ = GetTickCount64() + 10000; }

    bool open() {
        if (GetTickCount64() < retryAt_) return false;
        if (!module_ || !lock_) { fail(TempState::Failed); return false; }
        device_ = Handle(CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO", GENERIC_READ | GENERIC_WRITE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
        if (!device_) {
            const DWORD e = GetLastError();
            fail(e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? TempState::NoDriver : TempState::Failed);
            return false;
        }
        DWORD got = 0;
        if (!DeviceIoControl(device_.get(), kLoad, module_, moduleSize_, nullptr, 0, &got, nullptr)) { fail(TempState::Failed); return false; }
        return true;
    }

    void* module_ = nullptr;
    DWORD moduleSize_ = 0;
    float offset_ = 0;
    Handle device_, lock_;
    TempState state_ = TempState::Starting;
    ULONGLONG retryAt_ = 0;
    int failures_ = 0;
};

// Wie viele Handles es systemweit auf den Speicherbereich gibt; eines gehört dem Dienst selbst.
bool someoneReads(HANDLE mapping) {
    PUBLIC_OBJECT_BASIC_INFORMATION info{};
    return NtQueryObject(mapping, ObjectBasicInformation, &info, sizeof(info), nullptr) >= 0 && info.HandleCount > 1;
}

// ---- Dienst ----------------------------------------------------------------------------------

SERVICE_STATUS_HANDLE g_status = nullptr;
HANDLE g_stop = nullptr;
int g_module = 0;

void report(DWORD state, DWORD error = NO_ERROR) {
    SERVICE_STATUS s{SERVICE_WIN32_OWN_PROCESS, state, 0, error, 0, 0, 0};
    if (state == SERVICE_RUNNING) s.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    else if (state != SERVICE_STOPPED) s.dwWaitHint = 3000;
    SetServiceStatus(g_status, &s);
}

DWORD WINAPI control(DWORD code, DWORD, void*, void*) {
    if (code == SERVICE_CONTROL_INTERROGATE) return NO_ERROR;
    if (code != SERVICE_CONTROL_STOP && code != SERVICE_CONTROL_SHUTDOWN) return ERROR_CALL_NOT_IMPLEMENTED;
    report(SERVICE_STOP_PENDING);
    SetEvent(g_stop);
    return NO_ERROR;
}

// Schränkt den Dienst auf das ein, was er braucht: kein nachgeladener Code, keine Kindprozesse.
void harden() {
    PROCESS_MITIGATION_DYNAMIC_CODE_POLICY code{};
    code.ProhibitDynamicCode = 1;
    SetProcessMitigationPolicy(ProcessDynamicCodePolicy, &code, sizeof(code));
    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY binary{};
    binary.MicrosoftSignedOnly = 1;
    SetProcessMitigationPolicy(ProcessSignaturePolicy, &binary, sizeof(binary));
    PROCESS_MITIGATION_CHILD_PROCESS_POLICY child{};
    child.NoChildProcessCreation = 1;
    SetProcessMitigationPolicy(ProcessChildProcessPolicy, &child, sizeof(child));
}

void WINAPI serviceMain(DWORD, wchar_t**) {
    g_status = RegisterServiceCtrlHandlerExW(kName, control, nullptr);
    if (!g_status) return;
    report(SERVICE_START_PENDING);
    harden();
    DWORD error = NO_ERROR;
    const Handle stop(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    g_stop = stop.get();
    // Angemeldete Benutzer dürfen lesen, sonst nichts. Gibt es den Namen schon, gehört er jemand anderem.
    Access readers(L"D:P(A;;GA;;;SY)(A;;GR;;;IU)");
    Handle mapping;
    if (stop && readers.get()) mapping = Handle(CreateFileMappingW(INVALID_HANDLE_VALUE, readers.get(), PAGE_READWRITE, 0, sizeof(TempShared), kTempMapping));
    if (!mapping) error = GetLastError(); else if (GetLastError() == ERROR_ALREADY_EXISTS) error = ERROR_ALREADY_EXISTS;
    auto* const shared = error ? nullptr : static_cast<TempShared*>(MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(TempShared)));
    if (!error && !shared) error = GetLastError();
    if (shared) {
        PawnIo source(g_module);
        report(SERVICE_RUNNING);
        cpuTempServe(stop.get(), mapping.get(), shared, source);
        UnmapViewOfFile(shared);
    }
    report(SERVICE_STOPPED, error);
}

// ---- Einrichten und Entfernen ----------------------------------------------------------------

class Service {
public:
    explicit Service(SC_HANDLE h) : h_(h) {}
    ~Service() { if (h_) CloseServiceHandle(h_); }
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;
    SC_HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
private:
    SC_HANDLE h_;
};

// Eigener Ordner unter Programme: Nur Administratoren können dort Dateien austauschen.
bool paths(wchar_t (&folder)[MAX_PATH], wchar_t (&exe)[MAX_PATH]) {
    DWORD bytes = sizeof(folder);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion", L"ProgramFilesDir", RRF_RT_REG_SZ, nullptr, folder, &bytes) != ERROR_SUCCESS) return false;
    if (wcslen(folder) > MAX_PATH - 60) return false;
    wcscat_s(folder, L"\\Show Me Temperatur");
    swprintf_s(exe, L"%s\\ShowMeTemperatur.exe", folder);
    return true;
}

template <class F> bool within(int ms, F&& done) {
    for (; !done(); ms -= 100) { if (ms <= 0) return false; Sleep(100); }
    return true;
}

DWORD stateOf(SC_HANDLE service, DWORD* process = nullptr) {
    SERVICE_STATUS_PROCESS s{};
    DWORD need = 0;
    if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&s), sizeof(s), &need)) return 0;
    if (process) *process = s.dwProcessId;
    return s.dwCurrentState;
}

DWORD removeAll() {
    wchar_t folder[MAX_PATH], exe[MAX_PATH];
    if (!paths(folder, exe)) return ERROR_PATH_NOT_FOUND;
    const Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (!manager) return GetLastError();
    {
        const Service service(OpenServiceW(manager.get(), kName, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));
        if (service) {
            DWORD id = 0;
            stateOf(service.get(), &id);
            const Handle process(id ? OpenProcess(SYNCHRONIZE, FALSE, id) : nullptr);
            SERVICE_STATUS s;
            ControlService(service.get(), SERVICE_CONTROL_STOP, &s);
            within(5000, [&] { return stateOf(service.get()) == SERVICE_STOPPED; });
            if (process) WaitForSingleObject(process.get(), 3000);
            if (!DeleteService(service.get()) && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE) return GetLastError();
        } else if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST) {
            return GetLastError();
        }
    }
    auto gone = [](const wchar_t* path) { return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES; };
    // Die Kopie erbt einen Schreibschutz der EXE; damit ließe sie sich nicht löschen.
    if (!gone(exe)) SetFileAttributesW(exe, FILE_ATTRIBUTE_NORMAL);
    // Ein Virenscanner kann die Datei kurz festhalten.
    if (!within(5000, [&] { return gone(exe) || DeleteFileW(exe); })) return ERROR_SHARING_VIOLATION;
    if (!gone(folder) && !RemoveDirectoryW(folder)) return GetLastError();
    return NO_ERROR;
}

DWORD installNew() {
    wchar_t folder[MAX_PATH], exe[MAX_PATH], self[MAX_PATH], command[MAX_PATH + 40];
    if (!paths(folder, exe)) return ERROR_PATH_NOT_FOUND;
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!n || n == MAX_PATH) return ERROR_FILENAME_EXCED_RANGE;
    // Der Ordner muss neu entstehen, damit niemand vorher großzügigere Rechte darauf gesetzt haben kann.
    Access admins(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)");
    if (!admins.get() || !CreateDirectoryW(folder, admins.get()) || !CopyFileW(self, exe, TRUE)) return GetLastError();

    const Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE));
    if (!manager) return GetLastError();
    swprintf_s(command, L"\"%s\" %s", exe, kServe);
    SC_HANDLE made = nullptr;
    // Direkt nach dem Entfernen kann der alte Eintrag noch einen Moment bestehen.
    within(5000, [&] {
        made = CreateServiceW(manager.get(), kName, tr(L"Show Me CPU-Temperatur", L"Show Me CPU temperature"), SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_QUERY_STATUS,
                              SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_IGNORE, command, nullptr, nullptr, nullptr, nullptr, nullptr);
        return made || GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE;
    });
    if (!made) return GetLastError();
    const Service service(made);
    Text about;
    about.add(tr(L"Liest die CPU-Temperatur über den vorhandenen PawnIO-Treiber. Ausschalten in Show Me entfernt den Dienst.",
                 L"Reads the CPU temperature through the installed PawnIO driver. Switching it off in Show Me removes the service."));
    SERVICE_DESCRIPTIONW description{about.s};
    ChangeServiceConfig2W(made, SERVICE_CONFIG_DESCRIPTION, &description);
    // Von den Rechten des Systemkontos bleiben nur diese beiden.
    wchar_t keep[] = L"SeChangeNotifyPrivilege\0SeCreateGlobalPrivilege\0";
    SERVICE_REQUIRED_PRIVILEGES_INFOW rights{keep};
    if (!ChangeServiceConfig2W(made, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &rights) || !StartServiceW(made, 0, nullptr)) return GetLastError();
    return within(5000, [&] { return stateOf(made) == SERVICE_RUNNING; }) ? NO_ERROR : ERROR_SERVICE_REQUEST_TIMEOUT;
}

} // namespace

void cpuTempServe(HANDLE stop, HANDLE mapping, TempShared* shared, TempSource& source) {
    shared->version = kTempVersion;
    const Handle timer(CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
    const HANDLE waits[] = {stop, timer.get()};
    bool active = false;
    while (timer) {
        const bool wanted = someoneReads(mapping);
        if (wanted) {
            float v = kMissing;
            const TempState state = source.read(v);
            if (state != TempState::Starting) {
                InterlockedIncrement(&shared->sequence);
                shared->celsius = v;
                shared->state = state;
                InterlockedExchange64(&shared->stampMs, static_cast<LONG64>(GetTickCount64()));
                InterlockedIncrement(&shared->sequence);
            }
        } else if (active) {
            source.rest();
        }
        active = wanted;
        LARGE_INTEGER due;
        due.QuadPart = -10'000'000;
        // Ohne Leser darf Windows den Blick auf die Uhr mit anderen Weckvorgängen zusammenlegen.
        SetWaitableTimerEx(timer.get(), &due, 0, nullptr, nullptr, nullptr, wanted ? 50 : 500);
        if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) break;
    }
    source.rest();
}

int cpuTempMain(int argc, wchar_t** argv, int moduleResource) {
    if (argc != 2) return -1;
    if (!wcscmp(argv[1], kServe)) {
        g_module = moduleResource;
        wchar_t name[] = L"ShowMeTemperatur";
        const SERVICE_TABLE_ENTRYW table[] = {{name, serviceMain}, {nullptr, nullptr}};
        return StartServiceCtrlDispatcherW(table) ? 0 : 1;
    }
    if (!wcscmp(argv[1], kTempRemove)) return static_cast<int>(removeAll());
    if (wcscmp(argv[1], kTempInstall) != 0) return -1;
    Settings settings;          // nur für die Sprache von Name und Beschreibung des Dienstes
    settings.load();
    settings.applyLanguage();
    DWORD error = removeAll();  // auch ein älterer Stand wird vollständig ersetzt
    if (!error && (error = installNew()) != NO_ERROR) removeAll();
    return static_cast<int>(error);
}

} // namespace showme
