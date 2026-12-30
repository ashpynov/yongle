// Directional cursor navigation, following PANEGamepad's forward/angular proximity rule.
#pragma once
#include <span>

namespace core::input::navigation {
struct Point { double x = 0, y = 0; };
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Rect &) const = default;
    bool Contains(Point p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    Point Center() const { return {x + w / 2.0, y + h / 2.0}; }
};
enum class TargetKind { Button, TextRow };
struct Target {
    Rect bounds;
    TargetKind kind = TargetKind::Button;
    Point Aim() const {
        const auto center = bounds.Center();
        return {kind == TargetKind::TextRow ? bounds.x + bounds.w / 4.0 : center.x, center.y};
    }
};
// Current mouse position is the origin. If on a control, leave from its directional edge and exclude it.
// -1 leaves the cursor unchanged; never wraps to a button in the opposite direction.
int Closest(std::span<const Rect> buttons, Point mouse, int dx, int dy);
} // namespace core::input::navigation
