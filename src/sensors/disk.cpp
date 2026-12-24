#include "sensors/disk.h"
#include <winioctl.h>
#include <nvme.h>
#include <initguid.h>
#include <devpkey.h>
#include <pciprop.h>
#include <cfgmgr32.h>
#include <algorithm>
#include <cwchar>

namespace showme {

namespace {

constexpr double kGib = 1024.0 * 1024 * 1024;  // Größen wie im Explorer

Handle openDisk(int number) {
    wchar_t path[40];
    swprintf_s(path, L"\\\\.\\PhysicalDrive%d", number);
    return Handle(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
}

template <class In, class Out> bool ioctl(HANDLE h, DWORD code, const In& in, Out* out, DWORD outBytes) {
    DWORD got = 0;
    return DeviceIoControl(h, code, const_cast<In*>(&in), sizeof(In), out, outBytes, &got, nullptr) != 0;
}

void copyAscii(wchar_t (&to)[64], const char* from) {
    while (*from == ' ') ++from;
    size_t n = 0;
    for (; from[n] && n + 1 < std::size(to); ++n) to[n] = static_cast<unsigned char>(from[n]);
    while (n && to[n - 1] == L' ') --n;
    to[n] = 0;
}

ULONGLONG hash(const char* t) {
    ULONGLONG h = 14695981039346656037ull;
    for (; *t; ++t) h = (h ^ static_cast<unsigned char>(*t)) * 1099511628211ull;
    return h;
}

// Theoretischer Durchsatz der ausgehandelten PCIe-Verbindung eines NVMe-Laufwerks in MB/s.
float pcieLinkRate(DWORD diskNumber) {
    const GUID diskInterface = GUID_DEVINTERFACE_DISK;
    ULONG chars = 0;
    if (CM_Get_Device_Interface_List_SizeW(&chars, const_cast<GUID*>(&diskInterface), nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) || chars < 2)
        return kMissing;
    auto* list = static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, chars * sizeof(wchar_t)));
    if (!list) return kMissing;
    float rate = kMissing;
    if (!CM_Get_Device_Interface_ListW(const_cast<GUID*>(&diskInterface), nullptr, list, chars, CM_GET_DEVICE_INTERFACE_LIST_PRESENT)) {
        for (const wchar_t* path = list; *path && !has(rate); path += wcslen(path) + 1) {
            const Handle h(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
            STORAGE_DEVICE_NUMBER sdn{};
            DWORD got = 0;
            if (!h || !DeviceIoControl(h.get(), IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &sdn, sizeof(sdn), &got, nullptr) || sdn.DeviceNumber != diskNumber)
                continue;
            wchar_t id[MAX_DEVICE_ID_LEN];
            DEVPROPTYPE type = 0;
            ULONG bytes = sizeof(id);
            DEVINST node = 0;
            if (CM_Get_Device_Interface_PropertyW(path, &DEVPKEY_Device_InstanceId, &type, reinterpret_cast<BYTE*>(id), &bytes, 0) ||
                CM_Locate_DevNodeW(&node, id, CM_LOCATE_DEVNODE_NORMAL))
                break;
            for (int up = 0; up < 3 && !CM_Get_Parent(&node, node, 0); ++up) {
                ULONG speed = 0, width = 0;
                bytes = sizeof(speed);
                if (CM_Get_DevNode_PropertyW(node, &DEVPKEY_PciDevice_CurrentLinkSpeed, &type, reinterpret_cast<BYTE*>(&speed), &bytes, 0)) continue;
                bytes = sizeof(width);
                if (CM_Get_DevNode_PropertyW(node, &DEVPKEY_PciDevice_CurrentLinkWidth, &type, reinterpret_cast<BYTE*>(&width), &bytes, 0)) continue;
                constexpr float perLane[] = {0, 250, 500, 984.62f, 1969.23f, 3938.46f};
                if (speed >= 1 && speed <= 5) rate = perLane[speed] * static_cast<float>(width);
                break;
            }
            break;
        }
    }
    HeapFree(GetProcessHeap(), 0, list);
    return rate;
}

} // namespace

void DiskSensor::rebase() { for (State& s : state_) s.primed = false; }

void DiskSensor::scan(Snapshot& s) {
    scan_ = false;
    DiskInfo found[kMaxDisks];
    ULONGLONG serials[kMaxDisks]{};
    int count = 0;
    for (int n = 0; n < 32 && count < kMaxDisks; ++n) {
        const Handle h = openDisk(n);
        if (!h) continue;
        DiskInfo d;
        d.number = n;
        alignas(8) char raw[1024]{};
        STORAGE_PROPERTY_QUERY q{};
        q.PropertyId = StorageDeviceProperty;
        if (ioctl(h.get(), IOCTL_STORAGE_QUERY_PROPERTY, q, raw, sizeof(raw) - 1)) {
            const auto& desc = *reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(raw);
            if (desc.ProductIdOffset && desc.ProductIdOffset < sizeof(raw)) copyAscii(d.name, raw + desc.ProductIdOffset);
            if (desc.SerialNumberOffset && desc.SerialNumberOffset < sizeof(raw)) serials[count] = hash(raw + desc.SerialNumberOffset);
            d.nvme = desc.BusType == BusTypeNvme;
            d.removable = desc.RemovableMedia || desc.BusType == BusTypeUsb || desc.BusType == BusTypeSd || desc.BusType == BusTypeMmc;
        }
        DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
        q.PropertyId = StorageDeviceSeekPenaltyProperty;
        d.ssd = d.nvme || (ioctl(h.get(), IOCTL_STORAGE_QUERY_PROPERTY, q, &seek, sizeof(seek)) && !seek.IncursSeekPenalty);
        DISK_GEOMETRY_EX geo{};
        DWORD got = 0;
        if (DeviceIoControl(h.get(), IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo, sizeof(geo), &got, nullptr))
            d.sizeGb = static_cast<double>(geo.DiskSize.QuadPart) / kGib;
        if (d.nvme) d.theoreticalMBs = pcieLinkRate(static_cast<DWORD>(n));
        d.health = d.ssd ? Avail::Pending : Avail::Unsupported;
        found[count++] = d;
    }

    const DWORD drives = GetLogicalDrives();
    for (int l = 0; l < 26; ++l) {
        if (!(drives >> l & 1)) continue;
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + l), L':', L'\\', 0};
        const UINT type = GetDriveTypeW(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
        const wchar_t path[] = {L'\\', L'\\', L'.', L'\\', root[0], L':', 0};
        const Handle v(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        alignas(8) BYTE raw[512];
        DWORD got = 0;
        if (!v || !DeviceIoControl(v.get(), IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, raw, sizeof(raw), &got, nullptr)) continue;
        const auto& ext = *reinterpret_cast<const VOLUME_DISK_EXTENTS*>(raw);
        for (DWORD e = 0; e < ext.NumberOfDiskExtents; ++e)
            for (int i = 0; i < count; ++i) {
                if (static_cast<DWORD>(found[i].number) != ext.Extents[e].DiskNumber) continue;
                const size_t len = wcslen(found[i].letters);
                if (len + 4 >= std::size(found[i].letters) || wcschr(found[i].letters, root[0])) continue;
                swprintf_s(found[i].letters + len, std::size(found[i].letters) - len, L"%s%c:", len ? L" " : L"", root[0]);
            }
    }

    // Bekannte Geräte behalten ihre Zähler und Höchstwerte, neue beginnen von vorn.
    State next[kMaxDisks];
    for (int i = 0; i < count; ++i) {
        for (int k = 0; k < s.diskCount; ++k) {
            if (state_[k].number != found[i].number || state_[k].serial != serials[i]) continue;
            next[i] = std::move(state_[k]);
            state_[k].number = -1;
            const DiskInfo& old = s.disk[k];
            found[i].peakReadMBs = old.peakReadMBs; found[i].peakWriteMBs = old.peakWriteMBs;
            found[i].tempC = old.tempC; found[i].tempWarnC = old.tempWarnC; found[i].tempCritC = old.tempCritC;
            found[i].wearPercent = old.wearPercent; found[i].sparePercent = old.sparePercent;
            found[i].criticalWarning = old.criticalWarning; found[i].health = old.health;
            break;
        }
        next[i].number = found[i].number;
        next[i].serial = serials[i];
        found[i].id = serials[i] ^ (static_cast<ULONGLONG>(found[i].number) + 1) * 0x9E3779B97F4A7C15ull;
    }
    for (int i = 0; i < kMaxDisks; ++i) {
        state_[i] = std::move(next[i]);
        s.disk[i] = i < count ? found[i] : DiskInfo{};
    }
    s.diskCount = count;
}

void DiskSensor::sample(Snapshot& s) {
    if (scan_) scan(s);
    for (int i = 0; i < s.diskCount; ++i) {
        State& st = state_[i];
        DiskInfo& info = s.disk[i];
        // Ein dauerhaft offenes Handle würde „Hardware sicher entfernen“ blockieren.
        Handle temporary;
        if (info.removable) temporary = openDisk(st.number);
        else if (!st.handle) st.handle = openDisk(st.number);
        const HANDLE h = info.removable ? temporary.get() : st.handle.get();
        DISK_PERFORMANCE p{};
        DWORD got = 0;
        if (!h || !DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, nullptr, 0, &p, sizeof(p), &got, nullptr)) {
            info.io = Avail::Failed;
            st.primed = false;
            st.handle.reset();
            scan_ = true;
            continue;
        }
        const DWORD ops = p.ReadCount + p.WriteCount;
        const double span = static_cast<double>(p.QueryTime.QuadPart - st.query);
        if (st.primed && span > 0) {
            const double seconds = span / 1e7;
            const float read = static_cast<float>(static_cast<double>(p.BytesRead.QuadPart - st.read) / 1e6 / seconds);
            const float write = static_cast<float>(static_cast<double>(p.BytesWritten.QuadPart - st.write) / 1e6 / seconds);
            const DWORD done = ops - st.ops;
            const double busy = static_cast<double>(p.ReadTime.QuadPart - st.readTime + p.WriteTime.QuadPart - st.writeTime);
            s.value[idx(i, DiskMetric::Read)] = read;
            s.value[idx(i, DiskMetric::Write)] = write;
            s.value[idx(i, DiskMetric::Active)] = clampPercent(100.0 - 100.0 * static_cast<double>(p.IdleTime.QuadPart - st.idle) / span);
            s.value[idx(i, DiskMetric::Latency)] = done ? static_cast<float>(busy / 1e4 / done) : 0.f;
            s.value[idx(i, DiskMetric::Queue)] = static_cast<float>(p.QueueDepth);
            s.value[idx(i, DiskMetric::Iops)] = static_cast<float>(done / seconds);
            if (!has(info.peakReadMBs) || read > info.peakReadMBs) info.peakReadMBs = read;
            if (!has(info.peakWriteMBs) || write > info.peakWriteMBs) info.peakWriteMBs = write;
            info.io = Avail::Ok;
        }
        st.read = p.BytesRead.QuadPart; st.write = p.BytesWritten.QuadPart;
        st.readTime = p.ReadTime.QuadPart; st.writeTime = p.WriteTime.QuadPart;
        st.idle = p.IdleTime.QuadPart; st.query = p.QueryTime.QuadPart;
        st.ops = ops;
        st.primed = true;
    }
}

bool DiskSensor::nearlyHot(const Snapshot& s) {
    for (int i = 0; i < s.diskCount; ++i)
        if (has(s.disk[i].tempC) && has(s.disk[i].tempCritC) && s.disk[i].tempC >= s.disk[i].tempCritC - 10) return true;
    return false;
}

void DiskSensor::sampleHealth(Snapshot& s) {
    for (int i = 0; i < s.diskCount; ++i) {
        DiskInfo& d = s.disk[i];
        if (!d.ssd) continue;
        d.tempC = kMissing;  // scheitert das Lesen, gilt der alte Wert nicht weiter
        const Handle h = openDisk(d.number);
        if (!h) continue;
        bool any = false;

        alignas(8) BYTE raw[1024]{};
        STORAGE_PROPERTY_QUERY tq{};
        tq.PropertyId = StorageDeviceTemperatureProperty;
        if (ioctl(h.get(), IOCTL_STORAGE_QUERY_PROPERTY, tq, raw, sizeof(raw))) {
            const auto& t = *reinterpret_cast<const STORAGE_TEMPERATURE_DATA_DESCRIPTOR*>(raw);
            if (t.InfoCount && t.TemperatureInfo[0].Temperature > 0) { d.tempC = t.TemperatureInfo[0].Temperature; any = true; }
            if (t.WarningTemperature > 0) d.tempWarnC = t.WarningTemperature;
            if (t.CriticalTemperature > 0) d.tempCritC = t.CriticalTemperature;
        }
        if (d.nvme) {
            struct {
                STORAGE_PROPERTY_ID id;
                STORAGE_QUERY_TYPE type;
                STORAGE_PROTOCOL_SPECIFIC_DATA data;
                BYTE log[512];
            } q{};
            static_assert(offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters) == 8);
            q.id = StorageDeviceProtocolSpecificProperty;
            q.type = PropertyStandardQuery;
            q.data.ProtocolType = ProtocolTypeNvme;
            q.data.DataType = NVMeDataTypeLogPage;
            q.data.ProtocolDataRequestValue = NVME_LOG_PAGE_HEALTH_INFO;
            q.data.ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
            q.data.ProtocolDataLength = sizeof(q.log);
            DWORD got = 0;
            if (DeviceIoControl(h.get(), IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), &q, sizeof(q), &got, nullptr) && got >= sizeof(q)) {
                const auto& log = *reinterpret_cast<const NVME_HEALTH_INFO_LOG*>(q.log);
                const int kelvin = log.Temperature[0] | log.Temperature[1] << 8;
                if (kelvin > 200 && !has(d.tempC)) d.tempC = static_cast<float>(kelvin - 273);
                d.wearPercent = log.PercentageUsed;
                d.sparePercent = log.AvailableSpare;
                d.criticalWarning = log.CriticalWarning.AsUchar;
                any = true;
            }
        }
        d.health = any ? Avail::Ok : Avail::Unsupported;
    }
}

void DiskSensor::sampleFreeSpace(Snapshot& s) {
    for (int i = 0; i < s.diskCount; ++i) {
        DiskInfo& d = s.disk[i];
        double sum = -1;
        for (const wchar_t* p = d.letters; *p; ++p) {
            if (p[1] != L':') continue;
            const wchar_t root[] = {*p, L':', L'\\', 0};
            ULARGE_INTEGER avail{};
            if (GetDiskFreeSpaceExW(root, nullptr, nullptr, &avail)) sum = std::max(sum, 0.0) + static_cast<double>(avail.QuadPart) / kGib;
        }
        d.freeGb = sum;
    }
}

} // namespace showme
