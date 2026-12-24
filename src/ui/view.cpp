#include "ui/view.h"
#include <algorithm>

namespace showme {

Element* Elements::add(float x, float y, float w, float h, int id, const wchar_t* name) {
    if (count == kMax) return nullptr;
    Element& e = item[count++];
    e = {x, y, w, h, id, {}, {}, false};
    e.name.add(name);
    return &e;
}

int Elements::hit(float x, float y, bool texts) const {
    for (int i = count - 1; i >= 0; --i)
        if ((texts || item[i].id < act::kInfo) && y >= item[i].under && x >= item[i].x && x < item[i].x + item[i].w && y >= item[i].y && y < item[i].y + item[i].h) return i;
    return -1;
}

int Elements::find(int id) const {
    for (int i = 0; i < count; ++i) if (item[i].id == id) return i;
    return -1;
}

Color dataColor(const Theme& t, Resource r) {
    switch (r) {
        case Resource::Cpu: case Resource::Gpu: return t.compute;
        case Resource::Ram: case Resource::Vram: return t.memory;
        default: return t.io;
    }
}

int cellUnit(double totalGb, int maxCells) {
    int unit = 1;
    while (totalGb / unit > maxCells + 0.01) unit *= 2;
    return unit;
}

Element* Painter::element(float x, float y, float w, float h, int id, const wchar_t* name) {
    Element* const q = c.firstPass() ? e.add(x, y + dy, w, h, id, name) : nullptr;
    if (q) q->under = under;
    return q;
}

void Painter::say(float x, float y, float w, float h, const wchar_t* name, const wchar_t* value) {
    if (!name[0]) return;
    if (Element* q = element(x, y, w, h, act::kInfo + e.count, name)) q->value.add(value);
}

void Painter::textLink(float right, float y, float w, const wchar_t* text, int id) {
    element(right - w, y - 16, w + 6, 24, id, text);
    const bool hot = state.hover >= 0 && state.hover < e.count && e.item[state.hover].id == id;
    c.text(right, y, text, Style::Small, hot ? t.ink : t.sec, Align::Right);
    const float width = c.firstPass() ? 0 : c.textWidth(text, Style::Small);
    if (width > 0) c.rect(right - width, y + 3, width, 1, hot ? t.ink : t.trace2);
}

void Painter::columnDot(float x, float y, float v, int row, int rows, float radius, Color color) {
    float a = std::clamp(v / 100 * static_cast<float>(rows) - static_cast<float>(row), 0.f, 1.f);
    if (row == 0 && v >= 0.5f) a = std::max(a, 0.12f);  // messbar ist sichtbar
    if (a >= 0.12f) c.dot(x, y, radius * (0.55f + 0.45f * a), color);
    else c.dot(x, y, radius * 0.42f, t.ghostDot);
}

void Painter::cells(float x, float y, float w, float h, int n, float filled, Color color, bool known) {
    const float pitch = w / static_cast<float>(n), gap = std::min(1.6f, pitch * 0.28f), r = std::min(2.f, pitch * 0.3f);
    for (int i = 0; i < n; ++i) {
        const float cx = x + static_cast<float>(i) * pitch;
        if (!known) { c.frameRect(cx, y, pitch - gap, h, 0.75f, t.trace2, r); continue; }
        c.rect(cx, y, pitch - gap, h, t.ghost, r);
        // Ein Rest unter einem Achtel wäre nur ein Strich, der wie ein Fehler aussieht.
        if (const float part = std::clamp(filled - static_cast<float>(i), 0.f, 1.f); part >= 0.125f || (!i && part > 0)) c.rect(cx, y, (pitch - gap) * std::max(part, 0.125f), h, color, r);
    }
}

void Painter::link(const Point* p, int n, float percent) {
    const bool known = has(percent);
    const Color color = !known || percent >= 0.8f ? t.trace2 : t.line;
    c.polyline(p, n, 1, color, known ? Dash{} : Dash{7, 4});
    const Point a = p[n - 2], b = p[n - 1];
    const float dx = b.x == a.x ? 0.f : b.x > a.x ? 1.f : -1.f, dyy = b.y == a.y ? 0.f : b.y > a.y ? 1.f : -1.f;
    const Point head[] = {{b.x - 3.2f * dx - 2.6f * dyy, b.y - 3.2f * dyy + 2.6f * dx}, b, {b.x - 3.2f * dx + 2.6f * dyy, b.y - 3.2f * dyy - 2.6f * dx}};
    c.polyline(head, 3, 1, color);
}

void Painter::levels(float x, float y, int n, float step, Color color, const float* value) {
    for (int k = 0; k < n; ++k, x += step) {
        const float v = value[k];
        if (!has(v)) { c.circle(x, y, 1.4f, 0.75f, t.trace2); continue; }
        const int level = v < 0.5f ? 0 : std::clamp(static_cast<int>(std::ceil(v / 20)), 1, 5);
        if (level) c.dot(x, y, 1.5f + 0.3f * static_cast<float>(level - 1), color, 0.56f + 0.11f * static_cast<float>(level - 1));
        else c.dot(x, y, 1.1f, t.ghostDot);
    }
}

void Painter::noMeasure(float x1, float y, float x2) {
    c.line(x1 + 2, y, x2 - 2, y, 0.75f, t.trace2);
    c.circle(x1, y, 1.75f, 1, t.trace2);
    c.circle(x2, y, 1.75f, 1, t.trace2);
}

void Painter::bar(float x, float y, float w, float h, float percent, Color color) {
    c.rect(x, y, w, h, t.ghost, h / 2);
    if (has(percent) && percent > 0) c.rect(x, y, std::max(1.f, w * std::min(percent, 100.f) / 100), h, color, h / 2);
}

void Painter::percentValue(float right, float baseline, float v, bool cause, bool critical) {
    if (c.firstPass()) return;
    const Color color = !cause ? t.ink : critical ? t.crit : t.warnText;
    Text n;
    n.percent(v);
    if (has(v)) {
        const Style unit = cause ? Style::UnitCause : Style::Unit;
        const float w = c.textWidth(L"%", unit);
        c.text(right, baseline, L"%", unit, color, Align::Right);
        right -= w + 2;
    }
    c.text(right, baseline, n.c_str(), cause ? Style::ValueCause : Style::Value, has(v) ? color : t.sec, Align::Right);
}

void Painter::focusRing(const Element& q) {
    c.frameRect(q.x + 4, q.y + 4, q.w - 8, q.h - 8, 2, t.ink, 4);
}

} // namespace showme
