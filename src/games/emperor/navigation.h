// Collect the game's real controls for directional cursor movement and list scrolling.
#pragma once
#include "core/input/navigation.h"
#include <vector>
namespace emperor::navigation {
bool Attach();
void ImageButtons(int x, int y, const void *table, int count); // 40-byte records, from resolution's draw hook
void InputImageButtons(int x, int y, const void *table, int count); // same records in the native input pass
void PainterButton(int x, int y, int w, int h); // real screen coordinates, Yongle's own controls
void BeginOverlay(); // before the options/pause painter draws this frame
void BeginGamePass(); // rebuild ministry controls from this pass's live input tables
void AfterGamePass(bool enabled); // focus a newly opened construction list after the opening click is released
bool Move(int dx, int dy); // true only when the cursor reached a target
// Offline layout regressions, using the test's mapped game variables; no input or hooks.
bool StepListForTest(core::input::navigation::Point mouse, int dy, core::input::navigation::Point &aim);
void ReportListForTest(void *list);
void BuildListForTest();
bool TakeBuildFocusForTest(bool enabled, bool released, core::input::navigation::Point &aim);
std::vector<core::input::navigation::Target> ReadButtonsForTest(int layout, int x, int y, const void *table, int count);
} // namespace emperor::navigation
