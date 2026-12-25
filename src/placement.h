// 選字表定位：貼著輸入中的文字，但絕不遮住它。純計算，方便測試。
#pragma once
#include <algorithm>

struct Box { int left, top, right, bottom; };
struct Pos { int x, y; };

// 依序嘗試：下方、上方、右側、左側。四邊都放不下（視窗比畫面還大）才會重疊。
inline Pos placeBeside(const Box& text, int w, int h, const Box& screen, int gap) {
    auto clampX = [&](int x) { return std::max(screen.left, std::min(x, screen.right - w)); };
    auto clampY = [&](int y) { return std::max(screen.top, std::min(y, screen.bottom - h)); };
    if (text.bottom + gap + h <= screen.bottom) return {clampX(text.left), clampY(text.bottom + gap)};
    if (text.top - gap - h >= screen.top) return {clampX(text.left), clampY(text.top - gap - h)};
    if (text.right + gap + w <= screen.right) return {clampX(text.right + gap), clampY(text.top)};
    if (text.left - gap - w >= screen.left) return {clampX(text.left - gap - w), clampY(text.top)};
    return {clampX(text.left), clampY(text.bottom + gap)};
}
