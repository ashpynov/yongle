#include "games/emperor/navigation.h"

#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/input/gamepad.h"
#include "core/input/navigation.h"
#include "core/log.h"
#include "core/options/options_host.h"
#include "core/ui/game_menu_layout.h"
#include "core/ui/panel.h"
#include "games/emperor/resolution.h"
#include "games/emperor/site.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

// Emperor.exe 1.0.1.0: buttons_draw (40-byte records), image_buttons_draw and
// text_buttons_handle (28-byte records). Observe their tables; never invoke a callback.
namespace emperor::navigation {
namespace {
namespace nav = core::input::navigation;
namespace oh = core::options::options_host;
const Site kImages{"navigation_image_buttons", 0x449b40, {0x8b, 0x44, 0x24, 0x10, 0x85, 0xc0, 0x0f, 0x8e}};
const Site kText{"navigation_text_buttons", 0x44a710, {0x8b, 0x44, 0x24, 0x10, 0x53, 0x55, 0x56, 0x57}};
const Site kTextHover{"navigation_text_hover", 0x44a830, {0x8b, 0x44, 0x24, 0x10, 0x53, 0x55, 0x33, 0xc9}};
const Site kReportHit{"navigation_report_hit", 0x5c0e10, {0x0f, 0xbf, 0x91, 0x44, 0x01, 0x00, 0x00, 0x8b}};
const Site kReportList{"navigation_report_list", 0x5c0800, {0x57, 0x8b, 0xf9, 0xe8, 0xf8, 0xce, 0xe7, 0xff}};
const Site kBuildInput{"navigation_build_list", 0x402780, {0x51, 0xa1, 0x0c, 0x8e, 0x3f, 0x01, 0x8b, 0x15}};
const Site kReligionPortraits{"navigation_religion_portraits", 0x5a9d80, {0x83, 0xec, 0x34, 0x53, 0x55, 0x56, 0x57, 0x8b}};
const Site kImageInput{"navigation_image_input", 0x44a170, {0x53, 0x55, 0x8b, 0x6c, 0x24, 0x18, 0x33, 0xdb}};
const Site kMenuBar{"navigation_menu_bar", 0x449720, {0x57, 0x8b, 0x7c, 0x24, 0x08, 0x8b, 0x4c, 0x24}};
const Site kImageId{"navigation_image_id", 0x408170, {0x56, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x8b, 0xc7}};
const Site kImageSize{"navigation_image_size", 0x5cd800, {0x53, 0x55, 0x56, 0x8b, 0x74, 0x24, 0x10, 0x8b}};
const Site kMenuWidth{"navigation_menu_width", 0x535c70, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x04, 0x85, 0x18}};
const Var<unsigned char> kScreen{0x10de045}, kLeftHeld{0x10de06c};
const Var<int> kWidth{0x10de01c}, kHeight{0x10de018}, kCategory{0x115f594}, kMenu{0xa59a08};
const Var<int> kInfo{0x1312b1c}, kDialogX{0x10de014}, kDialogY{0x10de010};
const Var<DWORD> kDropdown{0xa59a48};
const Var<int> kBuildCount{0xa59a0c}, kBuildTop{0xa59a04};
const Var<int> kSidebarX{0x13f8e0c}, kNoSidebar{0x13f8e20}, kViewRight{0x13f8e08};
const Var<int> kEditor{0x88ec38}, kSidebarWidth{0x115f52c};
constexpr DWORD kBuildRows = 0x81b708;
core::diag::Feature g_feature{"gamepad cursor navigation (games/emperor/navigation)"};
bool g_attached = false;
using Images_fn = void(__cdecl *)(int, int, void *, int);
using Text_fn = int(__cdecl *)(int, int, void *, int);
using MenuBar_fn = void(__cdecl *)(void *, int);
Images_fn o_Images = nullptr;
Text_fn o_Text = nullptr;
Text_fn o_TextHover = nullptr;
using ReportHit_fn = bool(__fastcall *)(void *, void *, int, int);
using ReportList_fn = void(__fastcall *)(void *, void *);
ReportHit_fn o_ReportHit = nullptr;
ReportList_fn o_ReportList = nullptr;
Text_fn o_ImageInput = nullptr;
using BuildInput_fn = int(__cdecl *)();
BuildInput_fn o_BuildInput = nullptr;
using ReligionPortraits_fn = void(__fastcall *)(void *, void *);
ReligionPortraits_fn o_ReligionPortraits = nullptr;
MenuBar_fn o_MenuBar = nullptr;

// The game can keep a static menu's picture for many frames. Retain its drawn buttons
// until its screen/context changes, replacing each table when the game presents it again.
struct Group {
    const void *table;
    int kind, x, y;
    std::vector<nav::Target> buttons;
};
std::vector<Group> g_groups;
std::vector<nav::Target> g_overlay;
std::array<int, 12> g_context{};
bool g_haveContext = false;
bool g_refreshReport = false;
bool g_focusBuild = false;
std::uint64_t g_buildClick = 0;

// Ministry grids use independent image buttons for each cell. Keep a snapshot,
// never dereference a cached list pointer after a report may have been rebuilt.
struct Grid {
    const void *id;
    nav::Rect area;
    int pitch, first, last;
};
std::vector<Grid> g_grids;
struct ScrollRequest { const void *id; int first, dy; };
ScrollRequest g_scroll{};

// Native text tables reserve fixed row slots, often followed by ordinary dialog
// buttons. The list's entry count and first visible index live outside the table.
struct List {
    DWORD table;
    int rows;
    DWORD count, first, scrollbar = 0;
};
const List *ListFor(const void *table)
{
    static constexpr List lists[] = {
        {0x85d550, 12, 0x1312df0, 0x1312e08, 0x1312d68}, // emperors (5a6440)
        {0x81bbc0, 10, 0x88ebec, 0x88ebe8, 0x1159778},   // files (5bb8c0)
        {0x819858, 19, 0x9cfd50, 0x9cfe14, 0x9cfd90},    // campaign list (431fe5)
        {0x81ae78, 15, 0xa5974c, 0xa59750},              // two layouts (446380)
        {0x81b020, 13, 0xa5974c, 0xa59750},
        {0x82ba78, 7, 0xc5dae0, 0xc5db08, 0xc5daf4},     // 485b90
        {0x846a98, 12, 0xc7eda0, 0xc7eda8},              // messages (494180)
        {0x8537d0, 20, 0x13f7f58, 0x10be7cc},            // 50a870
        {0x857f30, 10, 0x1192b30, 0x11a258c, 0x11a2578}, // 549885
    };
    for (const auto &list : lists) if (table == core::site::At<void>(list.table)) return &list;
    return nullptr;
}
int EntryCount(const List &list)
{
    // The editor and the game share a campaign dialog but use different collections.
    const DWORD count = list.table == 0x819858 && *core::site::At<int>(0x88ec38) == 1 ? 0x9cfd70 : list.count;
    return std::max(0, *core::site::At<int>(count));
}
bool StepList(nav::Point mouse, int dy, nav::Point &aim)
{
    for (const auto &grid : g_grids) {
        if (!grid.area.Contains(mouse)) continue;
        const nav::Point next{mouse.x, mouse.y + dy * grid.pitch};
        if (grid.area.Contains(next)) {
            for (const auto &group : g_groups) for (const auto &button : group.buttons) {
                if (button.bounds.Contains(next) && grid.area.Contains(button.Aim())) {
                    aim = button.Aim();
                    return true;
                }
            }
            return false;
        }
        if (grid.first + dy < 0 || grid.first + dy > grid.last) return false;
        g_scroll = {grid.id, grid.first, dy};
        aim = mouse;
        return true;
    }
    for (const auto &group : g_groups) {
        if (group.kind != 2) continue;
        const auto *list = ListFor(group.table);
        if (!list) continue;
        const auto &buttons = group.buttons;
        for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
            if (buttons[i].kind != nav::TargetKind::TextRow || !buttons[i].bounds.Contains(mouse)) continue;
            int &first = *core::site::At<int>(list->first);
            const int count = EntryCount(*list);
            if (first < 0 || first >= count || i + dy < -first || i + dy >= count - first) return false;
            if (i + dy >= 0 && i + dy < static_cast<int>(buttons.size()) &&
                buttons[i + dy].kind == nav::TargetKind::TextRow) {
                aim = buttons[i + dy].Aim();
                return true;
            }
            // Only scroll at an actual viewport edge. Keep the pointer over the
            // same slot while the next record moves underneath it.
            if (i + dy != -1 && i + dy != list->rows) return false;
            first += dy;
            if (list->scrollbar) {
                // Same position and thumb invalidation as scrollbar_set (5c02d0).
                *core::site::At<int>(list->scrollbar + 0x14) = first;
                *core::site::At<unsigned char>(list->scrollbar + 0x1c) = 0;
            }
            *core::site::At<unsigned char>(0x10de036) = 1;
            aim = buttons[i].Aim();
            return true;
        }
    }
    return false;
}

void Context(bool capturing = false)
{
    const bool report = *kScreen == 7;
    const std::array<int, 12> context{*kScreen, *kWidth, *kHeight, *kCategory, *kMenu,
                                    *kInfo, *kDialogX, *kDialogY, oh::IsOpen(),
                                    report ? *core::site::At<int>(0x88ec40) : 0,
                                    report ? *core::site::At<int>(0x88ec3c) : 0,
                                    report ? *core::site::At<unsigned char>(0x88f1c8) : 0};
    if (!g_haveContext || g_context != context) {
        g_groups.clear();
        g_grids.clear();
        g_scroll = {};
        const bool openedBuild = *kScreen == 6 && (!g_haveContext || g_context[0] != 6 ||
                                                  g_context[3] != *kCategory || g_context[4] != *kMenu);
        if (openedBuild) {
            const auto click = core::input::gamepad::LeftClickToken();
            g_focusBuild = click && click != g_buildClick && !oh::IsOpen();
            g_buildClick = click;
        }
        else if (*kScreen != 6 || oh::IsOpen()) g_focusBuild = false;
        g_context = context;
        g_haveContext = true;
    }
    // WM_TIMER can move the pointer before the native input pass starts.
    // Keep the previous targets until the first control of the new pass.
    if (capturing && g_refreshReport) {
        g_refreshReport = false;
        if (report) {
            g_groups.clear();
            g_grids.clear();
        }
    }
}
void Add(std::vector<nav::Target> &to, nav::Rect r, nav::TargetKind kind = nav::TargetKind::Button)
{
    // Keep only fully visible controls: their centre must be an actual clickable pixel.
    if (r.w <= 0 || r.h <= 0 || r.x < 0 || r.y < 0 || r.x + r.w > *kWidth || r.y + r.h > *kHeight) return;
    auto old = std::find_if(to.begin(), to.end(), [&](const nav::Target &t) { return t.bounds == r; });
    if (old != to.end()) { if (kind == nav::TargetKind::TextRow) old->kind = kind; }
    else if (to.size() < 1024) to.push_back({r, kind});
}
void AddTarget(std::vector<nav::Target> &to, const nav::Target &target) { Add(to, target.bounds, target.kind); }
template<class T> T Read(const unsigned char *p, int offset)
{
    T value;
    std::memcpy(&value, p + offset, sizeof(value));
    return value;
}
struct Capture { int x, y; const void *table; int count, kind; };
void CaptureNow(void *data)
{
    const auto &c = *static_cast<Capture *>(data);
    if (!c.table || c.count < 0 || c.count > 256 || oh::IsOpen()) return;
    const bool portraits = c.kind == 7 || c.table == core::site::At<void>(0x85d960);
    if (portraits && (*kScreen != 7 || *kCategory != 7 || *core::site::At<int>(0x88ec40) != 11)) return;
    Context(true);
    int ox = c.x, oy = c.y;
    if (c.kind == 1 || c.kind == 2 || c.kind == 4) {
        int dx = 0, dy = 0;
        emperor::resolution::InfoNavigationOffset(&dx, &dy);
        ox += dx; oy += dy;
    }
    const int kind = c.kind == 4 ? 0 : c.kind == 5 || c.kind == 6 || c.kind == 7 ? 2 : c.kind;
    const auto *table = static_cast<const unsigned char *>(c.table) + (c.kind == 5 ? 0x144 : 0);
    auto it = std::find_if(g_groups.begin(), g_groups.end(), [&](const Group &g) {
        return g.table == c.table && g.kind == kind && g.x == ox && g.y == oy;
    });
    if (it == g_groups.end()) {
        // A report can present well over 128 individual cell buttons in one pass.
        if (g_groups.size() >= 512) g_groups.erase(g_groups.begin());
        g_groups.push_back({c.table, kind, ox, oy, {}});
        it = g_groups.end() - 1;
    }
    auto &out = it->buttons;
    out.clear();
    const int stride = kind == 0 ? 40 : kind == 3 ? 16 : 28;
    const auto *list = kind == 2 ? ListFor(table) : nullptr;
    const int occupied = list ? std::clamp(EntryCount(*list) - std::max(0, *core::site::At<int>(list->first)), 0, list->rows) : 0;
    for (int i = 0; i < c.count; ++i) {
        // Religion portrait drawing (5a9d80) uses fixed slots, including gaps
        // for religions/heroes absent from this mission. These are the same
        // flags read by scenario::religion_available (408c90) and hero_available (426af0).
        if (portraits && (i >= 12 || !*core::site::At<unsigned char>(0xc5cae0 + 0x5c8 + i / 3) ||
                                      !*core::site::At<unsigned char>(0xc5cae0 + 0x5cc + i))) continue;
        const bool row = list && i < list->rows;
        if (row && i >= occupied) continue;
        const auto *p = table + i * stride;
        if (kind == 3) {
            if (!Read<DWORD>(p, 8) || Read<int>(p, 12) <= 0) continue;
            Add(out, {Read<short>(p, 0), Read<short>(p, 4), Read<short>(p, 2) - Read<short>(p, 0), 18}, nav::TargetKind::TextRow);
        }
        else if (kind == 0) {
            if (p[24] == 0 || p[24] == 2 || (!Read<DWORD>(p, 16) && !Read<DWORD>(p, 20))) continue;
            Add(out, {ox + Read<short>(p, 0), oy + Read<short>(p, 2), Read<short>(p, 4), Read<short>(p, 6)});
        }
        else {
            // +19 selects press/release/repeat behaviour, not visibility. Kind 0 is clickable,
            // and the gift rows at 0x82b860 use kind 3 (0x44a710 -> 0x449700 on left release).
            if (!Read<DWORD>(p, 8) && !Read<DWORD>(p, 12)) continue;
            int w = 0, h = 0;
            if (kind == 2) { w = Read<short>(p, 4) - Read<short>(p, 0); h = Read<short>(p, 6) - Read<short>(p, 2); }
            else {
                void *images = core::site::At<void>(0x1c42130);
                const int id = Function<int(__thiscall *)(void *, int)>(kImageId)(images, Read<int>(p, 4));
                if (id <= 0) continue;
                Function<void(__thiscall *)(void *, int, int *, int *)>(kImageSize)(images, id, &w, &h);
            }
            // Press/release kinds do not distinguish a menu row from a dialog button.
            // Default to the centre; only explicitly identified menu/list layouts use TextRow.
            Add(out, {ox + Read<short>(p, 0), oy + Read<short>(p, 2), w, h},
                row ? nav::TargetKind::TextRow : nav::TargetKind::Button);
        }
    }
}
void CaptureButtons(int x, int y, const void *table, int count, int kind)
{
    if (!g_attached) return;
    Capture c{x, y, table, count, kind};
    core::diag::Guarded(g_feature, &CaptureNow, &c);
}
void __fastcall ReligionPortraits_detour(void *self, void *)
{
    Original(o_ReligionPortraits, kReligionPortraits)(self, nullptr);
    // The report's live origin, as used for its portrait hit tests (5aa720).
    // Capture after drawing even when the native input pass skips the portraits
    // because an offering is unavailable; their information remains reachable.
    if (g_attached) core::diag::Guarded(g_feature, [](void *data) {
        const auto *p = static_cast<const unsigned char *>(data);
        Capture capture{Read<int>(p, 0x24), Read<int>(p, 0x28), core::site::At<void>(0x85d960), 12, 7};
        CaptureNow(&capture);
    }, self);
}
void CaptureBuildList(void *)
{
    Context();
    if (*kScreen != 6 || *kBuildCount < 1 || *kBuildCount > 32) return;
    // build_list_input (402780): uses the sidebar/view edge and the popup's
    // vertical inset. It refreshes every row's width before returning.
    const int right = *kNoSidebar == 1 && *kEditor != 1 ? *kViewRight : *kSidebarX;
    const int x = right - 258 + 161 - (*kSidebarWidth + 20);
    Capture capture{x, *kBuildTop + 110, core::site::At<void>(kBuildRows), *kBuildCount, 6};
    CaptureNow(&capture);
}
int __cdecl BuildInput_detour()
{
    const int menu = *kMenu, category = *kCategory;
    const int result = Original(o_BuildInput, kBuildInput)();
    // A click can open another submenu using the same table. Its new widths
    // become valid on the next input pass; never reuse the previous list then.
    if (g_attached && *kScreen == 6 && *kMenu == menu && *kCategory == category)
        core::diag::Guarded(g_feature, &CaptureBuildList, nullptr);
    return result;
}
int __cdecl TextHover_detour(int x, int y, void *table, int count)
{
    // Population only calls text_buttons_handle if the mouse is already over the button (53972c).
    if (*kScreen == 7) CaptureButtons(x, y, table, count, 2);
    return Original(o_TextHover, kTextHover)(x, y, table, count);
}
bool __fastcall ReportHit_detour(void *self, void *, int x, int y)
{
    // The Commerce view switch (40cf0d) embeds the same 28-byte record at +144.
    if (*kScreen == 7) CaptureButtons(x, y, self, 1, 5);
    return Original(o_ReportHit, kReportHit)(self, nullptr, x, y);
}
void CaptureGrid(void *self)
{
    Context(true);
    auto *p = static_cast<unsigned char *>(self);
    // list layout (5c06f0) embeds a scrollbar at +34. Exclude its 36-pixel strip.
    const int pitch = Read<int>(p, 0x14), rows = Read<int>(p, 0x4c), count = Read<int>(p, 0x44);
    const int width = Read<int>(p, 0xc);
    if (pitch <= 0 || pitch > *kHeight || rows <= 0 || rows > *kHeight / pitch || count <= rows ||
        width <= 36 || width > *kWidth) return;
    int first = Read<int>(p, 0x48);
    if (first < 0 || first > count - rows) return;
    if (g_scroll.id == self) {
        const int next = first + g_scroll.dy;
        if (first == g_scroll.first && next >= 0 && next <= count - rows) {
            first = next;
            std::memcpy(p + 0x48, &first, sizeof(first));
            p[0x50] = 0; // invalidate the thumb, as in 5c02d0
            *core::site::At<unsigned char>(0x10de036) = 1;
        }
        g_scroll = {};
    }
    const Grid grid{self, {Read<int>(p, 4), Read<int>(p, 8), width - 36, rows * pitch}, pitch, first, count - rows};
    for (auto &previous : g_grids) {
        if (previous.id == self) { previous = grid; return; }
    }
    g_grids.push_back(grid);
}
void __fastcall ReportList_detour(void *self, void *)
{
    if (g_attached && *kScreen == 7 && !oh::IsOpen()) core::diag::Guarded(g_feature, &CaptureGrid, self);
    Original(o_ReportList, kReportList)(self, nullptr);
}
void __cdecl Images_detour(int x, int y, void *table, int count)
{
    CaptureButtons(x, y, table, count, 1);
    Original(o_Images, kImages)(x, y, table, count);
}
int __cdecl Text_detour(int x, int y, void *table, int count)
{
    CaptureButtons(x, y, table, count, 2);
    return Original(o_Text, kText)(x, y, table, count);
}
int __cdecl ImageInput_detour(int x, int y, void *table, int count)
{
    CaptureButtons(x, y, table, count, 1);
    return Original(o_ImageInput, kImageInput)(x, y, table, count);
}
void __cdecl MenuBar_detour(void *table, int count)
{
    Original(o_MenuBar, kMenuBar)(table, count); // native drawing measures and writes x0/x1
    CaptureButtons(0, 0, table, count, 3);
}
bool AimAt(HWND window, nav::Point aim)
{
    POINT point{static_cast<LONG>(aim.x), static_cast<LONG>(aim.y)};
    point = core::display::ModeToClient(point);
    return ClientToScreen(window, &point) && SetCursorPos(point.x, point.y);
}
bool TakeBuildFocus(bool enabled, bool released, nav::Point &aim)
{
    Context();
    if (!enabled || core::input::gamepad::LeftClickToken() != g_buildClick) g_focusBuild = false;
    if (!g_focusBuild || !released || *kScreen != 6) return false;
    for (const auto &group : g_groups) {
        if (group.table != core::site::At<void>(kBuildRows) || group.buttons.empty()) continue;
        aim = group.buttons.front().Aim();
        g_focusBuild = false;
        return true;
    }
    return false;
}
void FocusBuildList(void *data)
{
    const bool enabled = *static_cast<bool *>(data);
    HWND window = core::display::GameWindow();
    const bool released = !*kLeftHeld && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    nav::Point aim;
    if (TakeBuildFocus(enabled && !core::ui::IsOpen() && window && GetForegroundWindow() == window, released, aim))
        AimAt(window, aim);
}
struct Movement { int dx, dy; bool moved = false; };
void MoveNow(void *data)
{
    if (core::ui::IsOpen() || *kLeftHeld || (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
    Context();
    auto &direction = *static_cast<Movement *>(data);
    HWND window = core::display::GameWindow();
    POINT mouse{};
    if (!window || GetForegroundWindow() != window || !GetCursorPos(&mouse) || !ScreenToClient(window, &mouse)) return;
    mouse = core::display::ClientToMode(mouse);
    const nav::Point origin{static_cast<double>(mouse.x), static_cast<double>(mouse.y)};
    if (!direction.dx && (direction.dy == -1 || direction.dy == 1) && *kScreen != 3 && !oh::IsOpen()) {
        nav::Point aim;
        if (StepList(origin, direction.dy, aim)) {
            direction.moved = AimAt(window, aim);
            return;
        }
    }
    std::vector<nav::Target> buttons;
    if (oh::IsOpen()) {
        int x = mouse.x, y = mouse.y;
        if (!direction.dx && oh::StepRow(x, y, direction.dy)) {
            direction.moved = AimAt(window, {static_cast<double>(x), static_cast<double>(y)});
            return;
        }
        for (auto r : g_overlay) {
            auto c = r.Aim();
            if (oh::CanNavigateTo(static_cast<int>(c.x), static_cast<int>(c.y))) AddTarget(buttons, r);
        }
    }
    else if (*kScreen == 3) {
        // A drop-down consumes input; never navigate to the city hidden below it.
        const auto *menu = core::site::At<core::ui::game_menu_layout::Menu>(*kDropdown);
        if (!*kDropdown || !menu->items || menu->count < 1 || menu->count > 64) return;
        const int width = Function<int(__cdecl *)(int)>(kMenuWidth)(menu->group) * 16;
        for (int i = 0; i < menu->count; ++i) {
            const auto &item = menu->items[i];
            if (item.handler) Add(buttons, {menu->x0 + 8, menu->y + 30 + item.y, width - 16, 20}, nav::TargetKind::TextRow);
        }
    }
    else {
        for (const auto &group : g_groups) for (auto r : group.buttons) AddTarget(buttons, r);
    }
    std::vector<nav::Rect> bounds;
    bounds.reserve(buttons.size());
    for (const auto &button : buttons) bounds.push_back(button.bounds);
    const int target = nav::Closest(bounds, origin, direction.dx, direction.dy);
    if (target < 0) return;
    direction.moved = AimAt(window, buttons[target].Aim());
}
} // namespace

bool Attach()
{
    for (const auto *site : {&kImages, &kText, &kImageInput, &kMenuBar, &kImageId, &kImageSize, &kMenuWidth,
                             &kTextHover, &kReportHit, &kReportList, &kBuildInput, &kReligionPortraits}) {
        if (!Matches(*site)) { core_log("emperor: cursor navigation disabled: %s does not match", site->name); return false; }
    }
    // Partial attachment is safe: detours pass through when collection is disabled.
    g_attached = Install(kImages, &Images_detour, o_Images) && Install(kText, &Text_detour, o_Text) &&
                 Install(kMenuBar, &MenuBar_detour, o_MenuBar) && Install(kImageInput, &ImageInput_detour, o_ImageInput) &&
                 Install(kTextHover, &TextHover_detour, o_TextHover) && Install(kReportHit, &ReportHit_detour, o_ReportHit) &&
                 Install(kReportList, &ReportList_detour, o_ReportList) && Install(kBuildInput, &BuildInput_detour, o_BuildInput) &&
                 Install(kReligionPortraits, &ReligionPortraits_detour, o_ReligionPortraits);
    core_log("emperor: gamepad cursor navigation %s", g_attached ? "attached" : "unavailable");
    return g_attached;
}
void ImageButtons(int x, int y, const void *table, int count) { CaptureButtons(x, y, table, count, 0); }
void InputImageButtons(int x, int y, const void *table, int count) { CaptureButtons(x, y, table, count, 4); }
void BeginOverlay() { g_overlay.clear(); }
void BeginGamePass()
{
    g_refreshReport = true;
    if (g_attached) core::diag::Guarded(g_feature, [](void *) { Context(); }, nullptr);
}
void AfterGamePass(bool enabled)
{
    if (g_attached) core::diag::Guarded(g_feature, &FocusBuildList, &enabled);
}
void PainterButton(int x, int y, int w, int h)
{
    if (g_attached && oh::IsOpen() && core::diag::Enabled(g_feature)) Add(g_overlay, {x, y, w, h});
}
bool Move(int dx, int dy)
{
    if (!g_attached) return false;
    Movement direction{dx, dy};
    return core::diag::Guarded(g_feature, &MoveNow, &direction) && direction.moved;
}
bool StepListForTest(nav::Point mouse, int dy, nav::Point &aim) { return StepList(mouse, dy, aim); }
void ReportListForTest(void *list) { CaptureGrid(list); }
void BuildListForTest() { CaptureBuildList(nullptr); }
bool TakeBuildFocusForTest(bool enabled, bool released, nav::Point &aim) { return TakeBuildFocus(enabled, released, aim); }
std::vector<nav::Target> ReadButtonsForTest(int layout, int x, int y, const void *table, int count)
{
    g_groups.clear();
    Capture capture{x, y, table, count, layout};
    core::diag::Guarded(g_feature, &CaptureNow, &capture);
    return g_groups.empty() ? std::vector<nav::Target>{} : g_groups.back().buttons;
}
} // namespace emperor::navigation
