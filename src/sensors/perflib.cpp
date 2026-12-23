#include "sensors/perflib.h"
#include <cwchar>

namespace showme {

bool PerfQuery::open(const GUID& set, ULONG counter, const wchar_t* instance, ULONG bufferBytes) {
    close();
    if (PerfOpenQueryHandle(nullptr, &query_) != ERROR_SUCCESS) { query_ = nullptr; return false; }
    buffer_ = static_cast<BYTE*>(VirtualAlloc(nullptr, bufferBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    capacity_ = buffer_ ? bufferBytes : 0;
    if (!buffer_ || !add(set, counter, instance)) { close(); return false; }
    return true;
}

bool PerfQuery::add(const GUID& set, ULONG counter, const wchar_t* instance) {
    alignas(8) BYTE block[sizeof(PERF_COUNTER_IDENTIFIER) + 256]{};
    const size_t nameBytes = (wcslen(instance) + 1) * sizeof(wchar_t);
    if (nameBytes > 248) return false;
    auto* id = reinterpret_cast<PERF_COUNTER_IDENTIFIER*>(block);
    id->CounterSetGuid = set;
    id->CounterId = single_ = counter;
    id->InstanceId = 0xFFFFFFFF;
    id->Size = static_cast<ULONG>((sizeof(*id) + nameBytes + 7) & ~size_t{7});
    memcpy(id + 1, instance, nameBytes);
    return PerfAddCounters(query_, id, id->Size) == ERROR_SUCCESS && id->Status == ERROR_SUCCESS;
}

bool PerfQuery::read() {
    if (!query_) return false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        ULONG need = 0;
        const ULONG r = PerfQueryCounterData(query_, reinterpret_cast<PERF_DATA_HEADER*>(buffer_), capacity_, &need);
        if (r == ERROR_SUCCESS) { filled_ = need; return true; }
        if (r != ERROR_NOT_ENOUGH_MEMORY || need > (64u << 20)) break;
        VirtualFree(buffer_, 0, MEM_RELEASE);
        capacity_ = need + need / 4;
        buffer_ = static_cast<BYTE*>(VirtualAlloc(nullptr, capacity_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!buffer_) { capacity_ = 0; break; }
    }
    filled_ = 0;
    return false;
}

void PerfQuery::close() {
    if (query_) PerfCloseQueryHandle(query_);
    if (buffer_) VirtualFree(buffer_, 0, MEM_RELEASE);
    query_ = nullptr;
    buffer_ = nullptr;
    capacity_ = filled_ = 0;
}

} // namespace showme
