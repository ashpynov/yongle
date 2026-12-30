// Prototype gamepad construction controls. All calls on the game thread.
#pragma once
namespace core::options { class Painter; }
namespace emperor::build_selection {
void RegisterSettings();
bool Attach(); // checks every new game function before enabling
void OnLoop(); // before every pass, including the paused options loop (clears held chords)
void AfterLoop(); // deferred eyedropper, after native input/grid coordinates have been updated
void OnCursorNavigated(bool moved); // plain DPAD: cancel city placement only after reaching a button
void StepInformation(int delta); // foreground game thread: open/cycle ministry information windows
void OpenInformation(int category); // open an available ministry directly, without toggling it closed
void StepConstruction(bool category, int delta); // bounded category/building selection on the game thread
void OpenOverview(bool map); // city summary or China map, using the native sidebar callbacks
void OpenCityDialog(bool messages); // native mission goals (false) or message list (true)
void StepOverlay(int delta); // -1/+1 cycles available keyboard overlays; 0 toggles like Space
bool BackFromMap(); // B: return to city only from the map without another dialog/menu
void OnPresent(unsigned long caller); // before the options window; ignores WM_PAINT / non-city frames
void DrawNoticesForTest(core::options::Painter &painter, int right, unsigned long long now);
} // namespace emperor::build_selection
