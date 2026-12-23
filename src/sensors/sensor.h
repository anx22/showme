// Gemeinsame Grundlagen der Sensoren.
#pragma once
#include <winsock2.h>
#include <windows.h>
#include "core/metrics.h"

namespace showme {

// Abstand zwischen zwei Abfragen in 100-ns-Schritten, unabhängig von Uhrumstellungen.
inline ULONGLONG now100ns() { ULONGLONG t; QueryInterruptTimePrecise(&t); return t; }

inline float clampPercent(double v) { return static_cast<float>(v < 0 ? 0 : v > 100 ? 100 : v); }

class Handle {
public:
    Handle() = default;
    explicit Handle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    Handle(Handle&& o) noexcept : h_(o.h_) { o.h_ = nullptr; }
    Handle& operator=(Handle&& o) noexcept { if (this != &o) { reset(); h_ = o.h_; o.h_ = nullptr; } return *this; }
    ~Handle() { reset(); }
    void reset() { if (h_) CloseHandle(h_); h_ = nullptr; }
    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
private:
    HANDLE h_ = nullptr;
};

} // namespace showme
