#include "ui/tray_icon.h"
#include <algorithm>
#include <cmath>
#include "ui/model.h"

namespace showme {

namespace {

struct Box { int8_t x, y, w, h; };
struct Glyph {
    Box body[3]; int bodies;   // Umrisse mit Kammer
    Box pin[8]; int pins;
    int top;                   // Kammer beginnt erst hier
    Box open, hole;            // Aussparung im Umriss, Lüfter
};
constexpr Glyph kGlyph[kResources] = {
    {{{3, 3, 10, 10}}, 1, {{5, 0, 1, 3}, {10, 0, 1, 3}, {5, 13, 1, 3}, {10, 13, 1, 3}, {0, 5, 3, 1}, {0, 10, 3, 1}, {13, 5, 3, 1}, {13, 10, 3, 1}}, 8, 0, {}, {}},
    {{{1, 3, 15, 9}}, 1, {{0, 1, 1, 14}, {5, 12, 1, 2}, {11, 12, 1, 2}, {5, 14, 7, 1}}, 4, 0, {}, {8, 5, 4, 4}},
    {{{4, 0, 8, 16}}, 1, {{1, 3, 3, 1}, {1, 7, 3, 1}, {1, 12, 3, 1}, {12, 3, 3, 1}, {12, 7, 3, 1}, {12, 12, 3, 1}}, 6, 0, {}, {}},
    {{{0, 3, 16, 8}}, 1, {{2, 11, 1, 3}, {5, 11, 1, 3}, {10, 11, 1, 3}, {13, 11, 1, 3}}, 4, 0, {}, {}},
    {{{1, 3, 4, 13}, {6, 3, 4, 13}, {11, 3, 4, 13}}, 3, {{0, 0, 16, 1}}, 1, 0, {}, {}},
    {{{2, 1, 12, 14}}, 1, {{2, 4, 12, 1}}, 1, 4, {}, {}},
    {{{1, 6, 14, 9}}, 1, {{4, 2, 8, 1}, {4, 2, 1, 4}, {11, 2, 1, 4}}, 3, 0, {5, 6, 6, 1}, {}}};

} // namespace

void TrayPicture::draw(int n, Resource r, float percent, TrayState state, const Theme& t) {
    size = std::clamp(n, 16, kMaxSize);
    n = size;
    std::fill_n(pixel, n * n, 0u);
    const int u = n >= 24 ? 2 : 1, pinWidth = n < 32 ? 1 : u;
    const Color line = state == TrayState::Paused || state == TrayState::Missing ? t.sec : t.ink;
    const Color fill = state == TrayState::Warning ? t.warnFill : state == TrayState::Critical ? t.crit : state == TrayState::Paused ? t.sec : t.ink;
    constexpr uint32_t kClear = 0;
    auto m = [n](int a) { return static_cast<int>(std::floor(static_cast<float>(a * n) / 16 + 0.5f)); };
    auto rect = [&](int x, int y, int w, int h, uint32_t c) {
        for (int j = std::max(0, y); j < std::min(n, y + h); ++j)
            for (int i = std::max(0, x); i < std::min(n, x + w); ++i) pixel[j * n + i] = c;
    };
    auto solid = [](Color c) { return c | 0xFF000000; };

    const Glyph& g = kGlyph[static_cast<int>(r)];
    for (int k = 0; k < g.bodies; ++k) {
        const Box& b = g.body[k];
        const int x = m(b.x), y = m(b.y), w = m(b.x + b.w) - x, h = m(b.y + b.h) - y;
        rect(x, y, w, u, solid(line)); rect(x, y + h - u, w, u, solid(line));
        rect(x, y, u, h, solid(line)); rect(x + w - u, y, u, h, solid(line));
        if (state == TrayState::Missing) continue;
        const int gap = b.w > 4 ? (n >= 32 ? 2 : 1) : 0;
        const int ix = x + u + gap, iw = w - 2 * (u + gap), iy = (g.top ? m(b.y + g.top) : y + u) + gap, ih = y + h - u - gap - iy;
        const int filled = !has(percent) || percent <= 0 ? 0 : std::clamp(static_cast<int>(std::lround(static_cast<float>(ih) * percent / 100)), 1, ih);
        rect(ix, iy + ih - filled, iw, filled, solid(fill));
    }
    for (int k = 0; k < g.pins; ++k) {
        const Box& p = g.pin[k];
        const int x = m(p.x), y = m(p.y);
        rect(x, y, p.w == 1 ? pinWidth : m(p.x + p.w) - x, p.h == 1 ? pinWidth : m(p.y + p.h) - y, solid(line));
    }
    if (g.open.w) rect(m(g.open.x), m(g.open.y), m(g.open.x + g.open.w) - m(g.open.x), u, kClear);
    if (g.hole.w && state != TrayState::Missing) {
        const int x = m(g.hole.x), y = m(g.hole.y), w = m(g.hole.x + g.hole.w) - x;
        rect(x, y, w, w, kClear);
        rect(x + u, y + u, w - 2 * u, w - 2 * u, solid(line));
    }
    if (state == TrayState::Paused || state == TrayState::Missing) {
        const int b = m(7), bar = std::max(2, u);
        rect(n - b, n - b, b, b, kClear);
        if (state == TrayState::Paused) {
            rect(n - b + u, n - b + u, bar, b - u, solid(t.ink));
            rect(n - bar, n - b + u, bar, b - u, solid(t.ink));
        } else {
            rect(n - b + u, n - (b + 1) / 2, b - u, bar, solid(t.ink));
        }
    }
    if (state == TrayState::Critical) {
        const int b = m(6);
        rect(n - b, 0, b, b, kClear);
        rect(n - b + u, 0, b - u, b - u, solid(t.crit));
    }
}

HICON TrayPicture::icon() const {
    BITMAPV5HEADER h{};
    h.bV5Size = sizeof(h); h.bV5Width = size; h.bV5Height = -size; h.bV5Planes = 1; h.bV5BitCount = 32; h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0xFF0000; h.bV5GreenMask = 0xFF00; h.bV5BlueMask = 0xFF; h.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    const HBITMAP color = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&h), DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) return nullptr;
    std::copy_n(pixel, size * size, static_cast<uint32_t*>(bits));
    uint8_t zero[kMaxSize * kMaxSize / 8]{};
    const HBITMAP mask = CreateBitmap(size, size, 1, 1, zero);
    ICONINFO info{TRUE, 0, 0, mask, color};
    const HICON icon = CreateIconIndirect(&info);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

float trayLoad(const Snapshot& s, const History& h, Resource r, const Thresholds& limits) {
    float best = kMissing;
    auto up = [&](float v) { if (has(v) && (!has(best) || v > best)) best = v; };
    switch (r) {
        case Resource::Cpu: return s.at(Metric::CpuTotal);
        case Resource::Gpu: return gpuLoad(s);
        case Resource::Vram: return s.at(Metric::GpuVram);
        case Resource::Ram: return s.at(Metric::MemUsed);
        case Resource::Pcie: return s.at(Metric::GpuPcieLoad);
        case Resource::Disk: for (int d = 0; d < s.diskCount; ++d) up(s.value[idx(d, DiskMetric::Active)]); return best;
        case Resource::Net:
            for (int n = 0; n < s.netCount; ++n) {
                if (s.net[n].tunnel) continue;
                const float in = s.at(n, NetMetric::Down), out = s.at(n, NetMetric::Up);
                const double down = netScale(h, limits, s, n, NetMetric::Down), send = netScale(h, limits, s, n, NetMetric::Up);
                if (down > 0 && has(in)) up(static_cast<float>(std::min(100.0, 100 * in / down)));
                if (send > 0 && has(out)) up(static_cast<float>(std::min(100.0, 100 * out / send)));
            }
            return best;
        default: return kMissing;
    }
}

Resource Dominant::update(const Snapshot& s, const History& h, const Diagnosis& d, const Thresholds& limits) {
    if (d.finding.severity != Severity::None) { rival_ = Resource::Count; return now_ = causeOf(d.finding.rule); }
    if (d.load == Load::Idle) { rival_ = Resource::Count; return now_ = Resource::Cpu; }
    // Belegter Speicher ist normal und zählt erst, wenn er knapp wird.
    auto weight = [&](Resource r) {
        const float v = trayLoad(s, h, r, limits);
        return !has(v) || ((r == Resource::Ram || r == Resource::Vram) && v < 90) ? 0.f : v;
    };
    Resource best = Resource::Cpu;
    for (int i = 0; i < kResources; ++i) if (weight(static_cast<Resource>(i)) > weight(best)) best = static_cast<Resource>(i);
    if (best == now_ || weight(best) < weight(now_) + 10) { rival_ = Resource::Count; return now_; }
    if (best != rival_) { rival_ = best; rivalSince_ = s.slot; }
    if (s.slot - rivalSince_ >= 3) { now_ = best; rival_ = Resource::Count; }
    return now_;
}

} // namespace showme
