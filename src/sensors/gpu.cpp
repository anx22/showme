#include "sensors/gpu.h"
#include <winternl.h>
#include <d3dkmthk.h>
#include <algorithm>
#include <cwchar>

namespace showme {

namespace {

template <class T> bool queryAdapter(UINT adapter, KMTQUERYADAPTERINFOTYPE type, T& data) {
    D3DKMT_QUERYADAPTERINFO q{};
    q.hAdapter = adapter;
    q.Type = type;
    q.pPrivateDriverData = &data;
    q.PrivateDriverDataSize = sizeof(data);
    return D3DKMTQueryAdapterInfo(&q) == 0;
}

void closeAdapter(UINT adapter) {
    D3DKMT_CLOSEADAPTER c{adapter};
    D3DKMTCloseAdapter(&c);
}

// Die Struktur ist groß; eine statische Instanz genügt, weil nur der Messfaden sie nutzt.
D3DKMT_QUERYSTATISTICS g_stats;

bool queryStats(D3DKMT_QUERYSTATISTICS_TYPE type, LUID luid, ULONG id) {
    memset(&g_stats, 0, sizeof(g_stats));
    g_stats.Type = type;
    g_stats.AdapterLuid = luid;
    if (type == D3DKMT_QUERYSTATISTICS_NODE) g_stats.QueryNode.NodeId = id;
    else if (type == D3DKMT_QUERYSTATISTICS_SEGMENT) g_stats.QuerySegment.SegmentId = id;
    return D3DKMTQueryStatistics(&g_stats) == 0;
}

// Nutzbarer Durchsatz einer PCIe-Verbindung je Richtung in GB/s nach Abzug der Leitungskodierung.
float pcieRate(int gen, int width) {
    constexpr float perLane[] = {0, 0.25f, 0.5f, 0.98462f, 1.96923f, 3.93846f, 7.56288f};
    return gen >= 1 && gen <= 6 ? perLane[gen] * static_cast<float>(width) : kMissing;
}

} // namespace

bool GpuSensor::attach(GpuInfo& info) {
    D3DKMT_ADAPTERINFO list[32]{};
    D3DKMT_ENUMADAPTERS2 e{};
    e.NumAdapters = static_cast<ULONG>(std::size(list));
    e.pAdapters = list;
    if (D3DKMTEnumAdapters2(&e) != 0) return false;

    // Maßgeblich ist die Karte mit dem größten eigenen Speicher, nicht die mit dem Bildschirm.
    ULONGLONG best = 0;
    int pick = -1;
    for (ULONG i = 0; i < e.NumAdapters; ++i) {
        D3DKMT_ADAPTERTYPE type{};
        D3DKMT_SEGMENTSIZEINFO size{};
        if (!queryAdapter(list[i].hAdapter, KMTQAITYPE_ADAPTERTYPE, type) || !type.RenderSupported || type.SoftwareDevice) continue;
        queryAdapter(list[i].hAdapter, KMTQAITYPE_GETSEGMENTSIZE, size);
        const ULONGLONG weight = size.DedicatedVideoMemorySize + 1;
        if (weight > best) { best = weight; pick = static_cast<int>(i); }
    }
    for (ULONG i = 0; i < e.NumAdapters; ++i)
        if (static_cast<int>(i) != pick) closeAdapter(list[i].hAdapter);
    if (pick < 0) return false;
    adapter_ = list[pick].hAdapter;
    luid_ = list[pick].AdapterLuid;

    static D3DKMT_ADAPTERREGISTRYINFO reg;
    if (queryAdapter(adapter_, KMTQAITYPE_ADAPTERREGISTRYINFO, reg)) wcsncpy_s(info.name, reg.AdapterString, _TRUNCATE);
    isNvidia_ = wcsstr(info.name, L"NVIDIA") != nullptr;
    D3DKMT_ADAPTERADDRESS address{};
    if (queryAdapter(adapter_, KMTQAITYPE_ADAPTERADDRESS, address)) { bus_ = address.BusNumber; device_ = address.DeviceNumber; }

    if (!queryStats(D3DKMT_QUERYSTATISTICS_ADAPTER, luid_, 0)) { release(); return false; }
    nodeCount_ = std::min<ULONG>(g_stats.QueryResult.AdapterInformation.NodeCount, kMaxNodes);
    segmentCount_ = std::min<ULONG>(g_stats.QueryResult.AdapterInformation.NbSegments, 32);
    info.computeSeparate = false;
    for (ULONG i = 0; i < nodeCount_; ++i) {
        nodes_[i] = {};
        D3DKMT_NODEMETADATA meta{};
        meta.NodeOrdinalAndAdapterIndex = i;
        if (!queryAdapter(adapter_, KMTQAITYPE_NODEMETADATA, meta)) continue;
        switch (meta.NodeData.EngineType) {
            case DXGK_ENGINE_TYPE_3D: nodes_[i].kind = Kind::Graphics; break;
            case DXGK_ENGINE_TYPE_COPY: nodes_[i].kind = Kind::Copy; break;
            case DXGK_ENGINE_TYPE_VIDEO_ENCODE: nodes_[i].kind = Kind::Encode; break;
            case DXGK_ENGINE_TYPE_VIDEO_DECODE: nodes_[i].kind = Kind::Decode; break;
            case DXGK_ENGINE_TYPE_OTHER:
                if (_wcsnicmp(meta.NodeData.FriendlyName, L"Compute", 7) == 0 || _wcsnicmp(meta.NodeData.FriendlyName, L"Cuda", 4) == 0) {
                    nodes_[i].kind = Kind::Compute;
                    info.computeSeparate = true;
                }
                break;
            default: break;
        }
    }
    return true;
}

void GpuSensor::release() {
    if (adapter_) closeAdapter(adapter_);
    adapter_ = 0;
    nodeCount_ = segmentCount_ = 0;
}

void GpuSensor::lost(GpuInfo& g) {
    nvidia_.stop();             // gehört zur alten Karte und startet mit der neuen wieder
    vendorRetryAt_ = 0;
    defaultLimitW_ = kMissing;
    luid_ = {};
    g = {};
    g.engines = Avail::Failed;
    g.vendor = isNvidia_ ? Avail::Failed : Avail::Unsupported;
}

void GpuSensor::rebase() {
    for (Node& n : nodes_) { n.time = 0; n.busy = false; }
}

void GpuSensor::sample(Snapshot& s, bool allEngines) {
    const ULONGLONG tick = GetTickCount64();
    if (!adapter_) {
        if (tick < retryAt_) return;
        if (!attach(s.gpu)) { lost(s.gpu); retryAt_ = tick + 10000; return; }
        s.gpu.engines = Avail::Pending;
    }
    sampleEngines(s, allEngines);
    if (!adapter_) lost(s.gpu);
    if (adapter_) sampleMemory(s);
    if (adapter_) sampleVendor(s);
}

void GpuSensor::sampleEngines(Snapshot& s, bool all) {
    // Jede Engine kostet rund 0,5 ms. Im Hintergrund fragen wir deshalb nur 3D und zuletzt aktive
    // Engines jedes Mal ab, ruhende reihum bei jedem vierten Durchgang.
    ++tick_;
    float top[6]{};
    bool seen[6]{};
    for (ULONG i = 0; i < nodeCount_; ++i) {
        Node& n = nodes_[i];
        if (n.kind == Kind::Ignored) continue;
        const bool due = all || n.busy || n.kind == Kind::Graphics || !n.time || (tick_ + i) % 4 == 0;
        if (due) {
            if (!queryStats(D3DKMT_QUERYSTATISTICS_NODE, luid_, i)) {
                // Treiber-Update oder Kartenwechsel: Adapter loslassen und später neu suchen.
                release();
                s.gpu.engines = Avail::Failed;
                retryAt_ = GetTickCount64() + 2000;
                return;
            }
            const ULONGLONG t = now100ns();
            const ULONGLONG run = static_cast<ULONGLONG>(g_stats.QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart);
            if (n.time && t > n.time && run >= n.running) {
                n.load = clampPercent(100.0 * static_cast<double>(run - n.running) / static_cast<double>(t - n.time));
                n.busy = run != n.running;
                seen[static_cast<int>(n.kind)] = true;
            }
            n.running = run;
            n.time = t;
        } else {
            seen[static_cast<int>(n.kind)] = true;  // ruhte bei der letzten Abfrage: load ist 0
        }
        top[static_cast<int>(n.kind)] = std::max(top[static_cast<int>(n.kind)], n.load);
    }
    auto store = [&](Metric m, Kind k) { if (seen[static_cast<int>(k)]) s.at(m) = top[static_cast<int>(k)]; };
    store(Metric::Gpu3D, Kind::Graphics);
    store(Metric::GpuCompute, Kind::Compute);
    store(Metric::GpuCopy, Kind::Copy);
    store(Metric::GpuEncode, Kind::Encode);
    store(Metric::GpuDecode, Kind::Decode);
    if (seen[static_cast<int>(Kind::Graphics)]) s.gpu.engines = Avail::Ok;
}

void GpuSensor::sampleMemory(Snapshot& s) {
    constexpr double kGib = 1024.0 * 1024 * 1024;
    ULONGLONG local = 0, limit = 0, shared = 0;
    for (ULONG i = 0; i < segmentCount_; ++i) {
        if (!queryStats(D3DKMT_QUERYSTATISTICS_SEGMENT, luid_, i)) return;
        const auto& seg = g_stats.QueryResult.SegmentInformation;
        if (seg.Aperture) shared += seg.BytesResident;
        else { local += seg.BytesResident; limit += seg.CommitLimit; }
    }
    s.at(Metric::GpuSharedGb) = static_cast<float>(static_cast<double>(shared) / kGib);
    if (!limit) return;
    s.gpu.vramGb = static_cast<double>(limit) / kGib;
    s.at(Metric::GpuVramGb) = static_cast<float>(static_cast<double>(local) / kGib);
    s.at(Metric::GpuVram) = clampPercent(100.0 * static_cast<double>(local) / static_cast<double>(limit));

    D3DKMT_ADAPTER_PERFDATA perf{};
    if (queryAdapter(adapter_, KMTQAITYPE_ADAPTERPERFDATA, perf)) {
        if (perf.Temperature) s.at(Metric::GpuTemp) = static_cast<float>(perf.Temperature) / 10.f;
        // Der Kernel meldet Zehntelprozent der Werks-Leistungsgrenze; Watt erst, wenn diese bekannt ist.
        if (perf.Power && has(defaultLimitW_)) s.at(Metric::GpuPower) = static_cast<float>(perf.Power) / 1000.f * defaultLimitW_;
    }
}

void GpuSensor::vendorStart() {
    wanted_ = true;
    vendorRetryAt_ = 0;
}

void GpuSensor::sampleVendor(Snapshot& s) {
    if (!isNvidia_) { s.gpu.vendor = Avail::Unsupported; return; }
    if (!wanted_) { s.gpu.vendor = Avail::OnDemand; return; }
    const ULONGLONG tick = GetTickCount64();
    if (!nvidia_.running()) {
        if (tick < vendorRetryAt_) { s.gpu.vendor = Avail::Failed; return; }
        vendorRetryAt_ = tick + 15000;
        vendorStarted_ = tick;
        s.gpu.vendor = nvidia_.start(bus_, device_) ? Avail::Pending : Avail::Failed;
        return;
    }
    NvidiaSample n;
    if (!nvidia_.latest(n, 4000 + pace_)) {
        s.gpu.vendor = tick - vendorStarted_ < 5000 ? Avail::Pending : Avail::Failed;
        return;
    }
    GpuInfo& g = s.gpu;
    g.vendor = Avail::Ok;
    if (n.valid & NvidiaSample::kMemCtl) s.at(Metric::GpuMemCtl) = n.memCtl;
    if (n.valid & NvidiaSample::kTemp && !has(s.at(Metric::GpuTemp))) s.at(Metric::GpuTemp) = n.tempC;
    if (n.valid & NvidiaSample::kPower) s.at(Metric::GpuPower) = n.powerW;
    if (n.valid & NvidiaSample::kClock) s.at(Metric::GpuClock) = n.clockMhz;
    if (n.valid & NvidiaSample::kPowerLimit) g.powerLimitW = n.powerLimitW;
    if (n.valid & NvidiaSample::kDefaultLimit) defaultLimitW_ = n.defaultLimitW;
    if (n.valid & NvidiaSample::kTempLimit) g.tempLimitC = n.tempLimitC;
    if (n.valid & NvidiaSample::kMaxClock) g.maxClockMhz = n.maxClockMhz;
    if (n.valid & NvidiaSample::kLinkMax) g.pcieGenMax = static_cast<int>(n.genMax);
    g.throttle = n.valid & NvidiaSample::kThrottle ? n.throttle : 0;
    if (n.valid & NvidiaSample::kLink) {
        g.pcieGen = static_cast<int>(n.gen);
        g.pcieWidth = static_cast<int>(n.width);
        g.pcieTheoretical = pcieRate(g.pcieGen, g.pcieWidth);
    }
    if (n.valid & NvidiaSample::kPcie) {
        s.at(Metric::GpuPcieRx) = n.rxGBs;
        s.at(Metric::GpuPcieTx) = n.txGBs;
        const float top = std::max(n.rxGBs, n.txGBs);
        if (g.pcieTheoretical > 0) s.at(Metric::GpuPcieLoad) = clampPercent(100.0 * top / g.pcieTheoretical);
        if (!has(g.pciePeak) || top > g.pciePeak) g.pciePeak = top;
    }
}

} // namespace showme
