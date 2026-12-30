#include "core/input/navigation.h"
#include <cmath>
#include <limits>

namespace core::input::navigation {
int Closest(std::span<const Rect> buttons, Point mouse, int dx, int dy)
{
    const double length = std::hypot(dx, dy);
    if (!length) return -1;
    int current = -1;
    double area = std::numeric_limits<double>::infinity();
    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        const auto &b = buttons[i];
        const double a = static_cast<double>(b.w) * b.h;
        if (b.w > 0 && b.h > 0 && b.Contains(mouse) && a < area) { current = i; area = a; }
    }
    Point origin = mouse;
    if (current >= 0) {
        const auto &b = buttons[current];
        origin = b.Center();
        if (dx) origin.x += (dx > 0 ? 1 : -1) * b.w / 2.0;
        if (dy) origin.y += (dy > 0 ? 1 : -1) * b.h / 2.0;
    }
    int result = -1;
    double best = -1;
    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        const auto &b = buttons[i];
        if (i == current || b.w <= 0 || b.h <= 0) continue;
        const Point c = b.Center();
        const double x = c.x - origin.x, y = c.y - origin.y, d2 = x * x + y * y;
        if (d2 < 0.00001) continue;
        const double projection = (dx * x + dy * y) / (length * std::sqrt(d2));
        if (projection <= 0.001) continue;
        // Triple the usual proximity score when the D-pad ray crosses the target.
        // A wide button can be directly ahead even when its centre is offset.
        const bool aligned = (dy == 0 && origin.y >= b.y && origin.y < b.y + b.h) ||
                             (dx == 0 && origin.x >= b.x && origin.x < b.x + b.w);
        const double score = (aligned ? 3.0 : 1.0) / ((3.0 - 2.0 * projection * projection) * (d2 + 0.00001));
        if (score > best) { best = score; result = i; }
    }
    return result;
}
} // namespace core::input::navigation
