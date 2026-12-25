#include "handwriting.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr int kGrid = 6, kDirs = 8, kDim = kGrid * kGrid * kDirs;
constexpr int kPoints = 8;       // 比對筆劃時每一劃取樣的點數
constexpr size_t kShortlist = 160;

typedef std::vector<InkStroke> Ink;

float length(const InkStroke& s) {
    float n = 0;
    for (size_t i = 1; i < s.size(); ++i) n += std::hypot(s[i].x - s[i - 1].x, s[i].y - s[i - 1].y);
    return n;
}

// 縮放到 0..1。瘦長的字（一、卜）只部分拉寬，否則「一」會變成一團雜訊
void normalize(Ink& ink) {
    float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
    for (auto& s : ink)
        for (auto& p : s) { l = std::min(l, p.x); r = std::max(r, p.x); t = std::min(t, p.y); b = std::max(b, p.y); }
    const float w = std::max(r - l, 1e-3f), h = std::max(b - t, 1e-3f), side = std::max(w, h);
    auto extent = [&](float v) { return std::sqrt(v / side); };
    const float sx = extent(w) / w, sy = extent(h) / h, cx = (l + r) / 2, cy = (t + b) / 2;
    for (auto& s : ink)
        for (auto& p : s) p = {(p.x - cx) * sx + 0.5f, (p.y - cy) * sy + 0.5f};
}

// 沿長度平均取 n 點
void resample(const InkStroke& s, InkPoint* out, int n) {
    const float step = length(s) / (n - 1);
    size_t i = 1;
    float done = 0;
    out[0] = s[0];
    for (int k = 1; k < n; ++k) {
        const float want = step * k;
        while (i < s.size()) {
            const float d = std::hypot(s[i].x - s[i - 1].x, s[i].y - s[i - 1].y);
            if (done + d >= want && d > 0) break;
            done += d;
            ++i;
        }
        if (i >= s.size()) { out[k] = s.back(); continue; }
        const float d = std::hypot(s[i].x - s[i - 1].x, s[i].y - s[i - 1].y), f = (want - done) / d;
        out[k] = {s[i - 1].x + (s[i].x - s[i - 1].x) * f, s[i - 1].y + (s[i].y - s[i - 1].y) * f};
    }
}

// 粗選用的特徵：每一格之內，各個方向的筆劃有多長。與筆順、筆劃數無關。
void feature(const Ink& ink, int8_t* out) {
    float f[kDim] = {};
    for (auto& s : ink)
        for (size_t i = 1; i < s.size(); ++i) {
            const float dx = s[i].x - s[i - 1].x, dy = s[i].y - s[i - 1].y, len = std::hypot(dx, dy);
            if (len < 1e-6f) continue;
            float dir = std::atan2(dy, dx) * (kDirs / 6.2831853f);
            if (dir < 0) dir += kDirs;
            const int d0 = (int)dir % kDirs, d1 = (d0 + 1) % kDirs;
            const float df = dir - (int)dir;
            const int steps = (int)(len * 24) + 1;
            for (int k = 0; k < steps; ++k) {
                const float u = (k + 0.5f) / steps;
                const float gx = (s[i - 1].x + dx * u) * kGrid - 0.5f, gy = (s[i - 1].y + dy * u) * kGrid - 0.5f;
                const int x0 = (int)std::floor(gx), y0 = (int)std::floor(gy);
                for (int a = 0; a < 4; ++a) {
                    const int x = x0 + (a & 1), y = y0 + (a >> 1);
                    if (x < 0 || y < 0 || x >= kGrid || y >= kGrid) continue;
                    const float w = (a & 1 ? gx - x0 : 1 - gx + x0) * (a >> 1 ? gy - y0 : 1 - gy + y0) * len / steps;
                    f[(y * kGrid + x) * kDirs + d0] += w * (1 - df);
                    f[(y * kGrid + x) * kDirs + d1] += w * df;
                }
            }
        }
    float sum = 1e-9f;
    for (float& v : f) { v = std::sqrt(v); sum += v * v; }
    const float scale = 400 / std::sqrt(sum);
    for (int i = 0; i < kDim; ++i) out[i] = (int8_t)std::min(127.f, f[i] * scale);
}

struct Sampled { InkPoint p[kPoints]; float len; };

std::vector<Sampled> sample(const Ink& ink) {
    std::vector<Sampled> out(ink.size());
    for (size_t i = 0; i < ink.size(); ++i) { resample(ink[i], out[i].p, kPoints); out[i].len = length(ink[i]); }
    return out;
}

float distance(const Sampled& a, const Sampled& b) {
    float d = 0;
    for (int i = 0; i < kPoints; ++i) d += std::hypot(a.p[i].x - b.p[i].x, a.p[i].y - b.p[i].y);
    const float ax = a.p[kPoints - 1].x - a.p[0].x, ay = a.p[kPoints - 1].y - a.p[0].y;
    const float bx = b.p[kPoints - 1].x - b.p[0].x, by = b.p[kPoints - 1].y - b.p[0].y;
    return d / kPoints + 0.35f * std::hypot(ax - bx, ay - by);
}

// 連筆：把相鄰幾劃接成一劃
Sampled joined(const Ink& ink, size_t from, size_t n) {
    InkStroke s;
    for (size_t i = from; i < from + n; ++i) s.insert(s.end(), ink[i].begin(), ink[i].end());
    Sampled r;
    resample(s, r.p, kPoints);
    r.len = length(s);
    return r;
}

// 依筆順對齊，容許一方把二、三劃連成一劃，或漏掉一劃
float ordered(const Ink& ai, const std::vector<Sampled>& a, const Ink& bi, const std::vector<Sampled>& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<float> cost((n + 1) * (m + 1), 1e9f);
    auto at = [&](size_t i, size_t j) -> float& { return cost[i * (m + 1) + j]; };
    at(0, 0) = 0;
    for (size_t i = 0; i <= n; ++i)
        for (size_t j = 0; j <= m; ++j) {
            const float c = at(i, j);
            if (c > 1e8f) continue;
            const float ri = (float)i / n - (float)j / m;
            if (std::fabs(ri) > 0.4f) continue;
            auto relax = [&](size_t x, size_t y, float d) { if (c + d < at(x, y)) at(x, y) = c + d; };
            if (i < n && j < m) relax(i + 1, j + 1, distance(a[i], b[j]));
            for (size_t k = 2; k <= 3; ++k) {
                if (i < n && j + k <= m && n < m) relax(i + 1, j + k, distance(a[i], joined(bi, j, k)) + 0.08f * k);
                if (i + k <= n && j < m && m < n) relax(i + k, j + 1, distance(joined(ai, i, k), b[j]) + 0.08f * k);
            }
            if (i < n) relax(i + 1, j, 0.25f + a[i].len * 0.6f);
            if (j < m) relax(i, j + 1, 0.25f + b[j].len * 0.6f);
        }
    return at(n, m) / std::max(n, m);
}

// 不理筆順：每次取最接近的一對
float unordered(const std::vector<Sampled>& a, const std::vector<Sampled>& b) {
    const size_t n = a.size(), m = b.size();
    struct Pair { float d; uint16_t i, j; };
    std::vector<Pair> pairs;
    pairs.reserve(n * m);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < m; ++j) pairs.push_back({distance(a[i], b[j]), (uint16_t)i, (uint16_t)j});
    std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.d < y.d; });
    std::vector<char> ua(n), ub(m);
    float sum = 0;
    for (auto& p : pairs)
        if (!ua[p.i] && !ub[p.j]) { ua[p.i] = ub[p.j] = 1; sum += p.d; }
    for (size_t i = 0; i < n; ++i) if (!ua[i]) sum += 0.25f + a[i].len * 0.6f;
    for (size_t j = 0; j < m; ++j) if (!ub[j]) sum += 0.25f + b[j].len * 0.6f;
    return sum / std::max(n, m);
}

Ink decode(const uint8_t* p, int count) {
    Ink ink(count);
    for (auto& s : ink) {
        s.resize(*p++);
        for (auto& q : s) { q = {p[0] / 255.f, p[1] / 255.f}; p += 2; }
    }
    normalize(ink);
    return ink;
}

}  // namespace

// 檔頭 "QHW1"，之後每個字：字碼 (3 bytes, LE)、筆劃數，每劃：點數、(x, y)…
bool Handwriting::load(std::string_view data) {
    entries_.clear();
    features_.clear();
    const uint8_t *p = (const uint8_t*)data.data(), *end = p + data.size();
    if (data.size() < 4 || std::memcmp(p, "QHW1", 4)) return false;
    for (p += 4; p < end;) {
        if (end - p < 4) break;
        Entry e = {(char32_t)(p[0] | p[1] << 8 | p[2] << 16), p + 4, p[3]};
        p += 4;
        bool ok = e.count > 0;
        for (int i = 0; ok && i < e.count; ++i) {
            ok = p < end && *p && end - p > *p * 2;
            if (ok) p += 1 + *p * 2;
        }
        if (!ok) { entries_.clear(); return false; }
        entries_.push_back(e);
    }
    features_.resize(entries_.size() * kDim);
    for (size_t i = 0; i < entries_.size(); ++i) feature(decode(entries_[i].strokes, entries_[i].count), &features_[i * kDim]);
    return loaded();
}

std::vector<char32_t> Handwriting::recognize(const std::vector<InkStroke>& input, size_t limit) const {
    Ink ink;
    for (auto& s : input) if (!s.empty()) ink.push_back(s);
    if (ink.empty() || !loaded()) return {};
    normalize(ink);
    for (auto& s : ink) {  // 去掉手震
        InkPoint p[24];
        resample(s, p, 24);
        InkStroke smooth(p, p + 24);
        for (int i = 1; i < 23; ++i) smooth[i] = {(p[i - 1].x + 2 * p[i].x + p[i + 1].x) / 4, (p[i - 1].y + 2 * p[i].y + p[i + 1].y) / 4};
        s = smooth;
    }
    std::vector<int8_t> f(kDim);
    feature(ink, f.data());

    struct Score { float s; size_t i; };
    std::vector<Score> all(entries_.size());
    for (size_t i = 0; i < entries_.size(); ++i) {
        const int8_t* g = &features_[i * kDim];
        int dot = 0;
        for (int k = 0; k < kDim; ++k) dot += f[k] * g[k];
        all[i] = {1 - dot / 160000.f, i};
    }
    auto less = [](const Score& a, const Score& b) { return a.s < b.s; };
    const size_t n = std::min(kShortlist, all.size());
    std::partial_sort(all.begin(), all.begin() + n, all.end(), less);
    all.resize(n);

    const auto mine = sample(ink);
    for (auto& c : all) {
        const Ink t = decode(entries_[c.i].strokes, entries_[c.i].count);
        const auto theirs = sample(t);
        c.s = std::min(ordered(ink, mine, t, theirs), unordered(mine, theirs)) + c.s * 0.6f;
    }
    std::sort(all.begin(), all.end(), less);

    std::vector<char32_t> out;
    for (auto& c : all) {
        const char32_t ch = entries_[c.i].ch;
        if (std::find(out.begin(), out.end(), ch) == out.end()) out.push_back(ch);
        if (out.size() == limit) break;
    }
    return out;
}
