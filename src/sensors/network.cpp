#include "sensors/network.h"
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <algorithm>
#include <cwchar>

namespace showme {

namespace {

bool isTunnel(const MIB_IF_ROW2& r) {
    return !r.InterfaceAndOperStatusFlags.HardwareInterface && !r.InterfaceAndOperStatusFlags.FilterInterface &&
           (r.Type == IF_TYPE_TUNNEL || r.Type == IF_TYPE_PPP || r.Type == IF_TYPE_PROP_VIRTUAL);
}

bool isPhysical(const MIB_IF_ROW2& r) {
    return r.InterfaceAndOperStatusFlags.HardwareInterface && !r.InterfaceAndOperStatusFlags.FilterInterface;
}

void CALLBACK changed(void* flag, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE) {
    InterlockedExchange(static_cast<volatile LONG*>(flag), 1);
}

} // namespace

void NetworkSensor::init() {
    NotifyIpInterfaceChange(AF_UNSPEC, changed, const_cast<LONG*>(&scan_), FALSE, &notification_);
}

NetworkSensor::~NetworkSensor() {
    if (notification_) CancelMibChangeNotify2(notification_);
}

void NetworkSensor::rebase() {
    for (State& s : state_) s.primed = false;
    InterlockedExchange(&scan_, 1);
}

void NetworkSensor::scan(Snapshot& s) {
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR) { InterlockedExchange(&scan_, 1); return; }
    NetInfo found[kMaxNets];
    State states[kMaxNets];
    int count = 0;
    for (int pass = 0; pass < 2; ++pass) {  // physische Adapter zuerst, Tunnel danach
        for (ULONG i = 0; i < table->NumEntries && count < kMaxNets; ++i) {
            const MIB_IF_ROW2& r = table->Table[i];
            if (r.OperStatus != IfOperStatusUp || !(pass == 0 ? isPhysical(r) : isTunnel(r))) continue;
            NetInfo& n = found[count];
            n.luid = r.InterfaceLuid.Value;
            n.index = r.InterfaceIndex;
            n.tunnel = pass == 1;
            n.wireless = r.Type == IF_TYPE_IEEE80211;
            wcsncpy_s(n.name, r.Alias, _TRUNCATE);
            wcsncpy_s(n.device, r.Description, _TRUNCATE);
            for (int k = 0; k < s.netCount; ++k)
                if (s.net[k].luid == n.luid) {
                    states[count] = state_[k];
                    n.peakDown = s.net[k].peakDown;
                    n.peakUp = s.net[k].peakUp;
                    n.state = s.net[k].state;
                }
            ++count;
        }
    }
    FreeMibTable(table);
    for (int i = 0; i < kMaxNets; ++i) {
        s.net[i] = found[i];
        state_[i] = states[i];
    }
    s.netCount = count;
}

void NetworkSensor::sample(Snapshot& s) {
    if (InterlockedExchange(&scan_, 0)) scan(s);
    for (int i = 0; i < s.netCount; ++i) {
        NetInfo& n = s.net[i];
        State& st = state_[i];
        MIB_IF_ROW2 r{};
        r.InterfaceLuid.Value = n.luid;
        if (GetIfEntry2(&r) != NO_ERROR || r.OperStatus != IfOperStatusUp) {
            n.state = Avail::Failed;
            st.primed = false;
            InterlockedExchange(&scan_, 1);
            continue;
        }
        const ULONGLONG t = now100ns();
        const ULONGLONG errors = r.InErrors + r.OutErrors, discards = r.InDiscards + r.OutDiscards;
        const ULONGLONG packets = r.InUcastPkts + r.InNUcastPkts + r.OutUcastPkts + r.OutNUcastPkts;
        // Manche virtuellen Adapter melden keine Geschwindigkeit; der Höchstwert von ULONG64 heißt „unbekannt“.
        n.linkDown = r.ReceiveLinkSpeed != ~0ull ? static_cast<double>(r.ReceiveLinkSpeed) / 1e6 : 0;
        n.linkUp = r.TransmitLinkSpeed != ~0ull ? static_cast<double>(r.TransmitLinkSpeed) / 1e6 : 0;
        if (st.primed && t > st.time && r.InOctets >= st.in && r.OutOctets >= st.out) {
            const double seconds = static_cast<double>(t - st.time) / 1e7;
            const float down = static_cast<float>(static_cast<double>(r.InOctets - st.in) * 8 / 1e6 / seconds);
            const float up = static_cast<float>(static_cast<double>(r.OutOctets - st.out) * 8 / 1e6 / seconds);
            s.value[idx(i, NetMetric::Down)] = down;
            s.value[idx(i, NetMetric::Up)] = up;
            n.errorsPerSec = static_cast<float>(static_cast<double>(errors - st.errors) / seconds);
            n.discardsPerSec = static_cast<float>(static_cast<double>(discards - st.discards) / seconds);
            n.packetsPerSec = packets >= st.packets ? static_cast<float>(static_cast<double>(packets - st.packets) / seconds) : kMissing;
            s.value[idx(i, NetMetric::Errors)] = n.errorsPerSec + n.discardsPerSec;
            n.errors = errors - st.errorsBase;
            n.discards = discards - st.discardsBase;
            if (!has(n.peakDown) || down > n.peakDown) n.peakDown = down;
            if (!has(n.peakUp) || up > n.peakUp) n.peakUp = up;
            n.state = Avail::Ok;
        } else if (!st.time || errors < st.errorsBase || discards < st.discardsBase) {
            st.errorsBase = errors;
            st.discardsBase = discards;
        }
        st.in = r.InOctets; st.out = r.OutOctets;
        st.errors = errors; st.discards = discards; st.packets = packets;
        st.time = t;
        st.primed = true;
    }
}

} // namespace showme
