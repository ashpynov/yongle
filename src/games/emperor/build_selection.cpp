#include "games/emperor/build_selection.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/input/gamepad.h"
#include "core/input/keys.h"
#include "core/log.h"
#include "core/options/options_host.h"
#include "core/settings/settings.h"
#include "core/ui/panel.h"
#include "games/emperor/build_catalog.h"
#include "games/emperor/navigation.h"
#include "games/emperor/options_original.h"
#include "games/emperor/options_window.h"
#include "games/emperor/site.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

// Evidence: Emperor.exe 1.0.1.0, game_wndproc -> 0x53c470 -> 0x53aa40 (category),
// sidebar click -> 0x404040 (menu/slot). 0x403920 prepares the availability table for all 48 menus,
// including trade-partner menus 7/19 and monument menu 17. Read-only catalog traversal uses that table.
namespace emperor::build_selection {
namespace {
namespace gp = core::input::gamepad;
namespace bc = emperor::build_catalog;
namespace co = core::options;

const Site kCategory{"build_category", 0x53aa40, {0x8b, 0x44, 0x24, 0x04, 0x53, 0xa3, 0x94, 0xf5}};
const Site kChoose{"build_choose", 0x404040, {0x53, 0x56, 0xe8, 0x59, 0x28, 0x0c, 0x00, 0x33}};
const Site kCancel{"build_cancel", 0x404880, {0x53, 0xe8, 0x1a, 0x20, 0x0c, 0x00, 0x8a, 0x1d}};
const Site kChild{"build_child_menu", 0x403c80, {0x8b, 0x44, 0x24, 0x04, 0x83, 0xc0, 0xe8, 0x3d}};
const Site kRefresh{"build_availability", 0x403920, {0x83, 0xec, 0x08, 0x53, 0x55, 0x56, 0x57, 0x33}};
const Site kPrepare{"build_prepare_category", 0x53a760, {0x83, 0xec, 0x08, 0x53, 0x55, 0x8b, 0x6c, 0x24}};
const Site kTradeOpen{"build_trade_open", 0x5db9c0, {0x66, 0x83, 0x3d, 0x7c, 0xce, 0xc5, 0x00, 0x00}};
const Site kTradeKind{"build_trade_kind", 0x402890, {0x8b, 0x44, 0x24, 0x04, 0x50, 0xe8, 0xc6, 0x90}};
const Site kTradeCity{"build_trade_city", 0x5db960, {0x53, 0x55, 0x56, 0x57, 0xb9, 0x60, 0xf9, 0x30}};
const Site kCityName{"build_city_name", 0x4451c0, {0x8a, 0x41, 0x07, 0x3c, 0xfe, 0x75, 0x04, 0x8d}};
const Site kBuildingGet{"pick_building_get", 0x47f1b0, {0xe8, 0x5b, 0x90, 0x07, 0x00, 0x8b, 0x4c, 0x24}};
const Site kBuildingCount{"pick_building_count", 0x554c00, {0x8b, 0x51, 0x04, 0x85, 0xd2, 0x75, 0x03, 0x33}};
// info_window_open reads the tile's building ID here, then the object's type at +0x14 (0x5a176c).
const Site kBuildingMapRead{"pick_building_map_read", 0x5a16c9, {0x0f, 0xbf, 0x04, 0x7d, 0x50, 0x37, 0xfc, 0x00}};
const Site kOpenInformation{"gamepad_open_information", 0x406d30, {0xa0, 0xdc, 0x57, 0x81, 0x00, 0x84, 0xc0, 0x74}};
const Site kInformationMap{"gamepad_information_categories", 0x855d30, {0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00}};
// Original report buttons: Population History/Society and Commerce Commodities/Traders.
const Site kPopulationView{"gamepad_population_view", 0x406e50, {0x8b, 0x0d, 0x3c, 0xec, 0x88, 0x00, 0x33, 0xc0}};
const Site kCommerceView{"gamepad_commerce_view", 0x406e80, {0xe8, 0x6b, 0x13, 0x00, 0x00, 0x8b, 0xc8, 0xe8}};
const Site kCommerceObject{"gamepad_commerce_object", 0x4081f0, {0xb8, 0x90, 0xf1, 0x88, 0x00, 0xc3, 0x90, 0x90}};
// 0x40b340 toggles the outer object's +0x38 before rebuilding the report via 0x406e80.
const Site kCommerceViewState{"gamepad_commerce_view_state", 0x40b398, {0x8a, 0x46, 0x38, 0x8b, 0x4c, 0x24, 0x08, 0x84}};
// Sidebar's City Summary button (0x855820); its object draws 0x5d8de0 via 0x5d7a10.
const Site kSummary{"gamepad_city_summary", 0x53a4a0, {0x56, 0xe8, 0x2a, 0xd5, 0x09, 0x00, 0x8b, 0xf0}};
// Native mission-goals menu callback checks objectives, then opens the goals object.
const Site kMissionGoals{"gamepad_mission_goals", 0x42f380, {0xb9, 0xa8, 0x4b, 0x2a, 0x01, 0xe8, 0x16, 0xc3}};
// Messages sidebar callback (0x855870) jumps to the native message-list setup.
const Site kMessages{"gamepad_messages", 0x405640, {0xe9, 0xfb, 0x1c, 0x14, 0x00, 0x90, 0x90, 0x90}};
const Site kMessagesOpen{"gamepad_messages_open", 0x547340, {0xe8, 0xfb, 0x00, 0x00, 0x00, 0xa1, 0x14, 0xe0}};
const Site kChinaMap{"gamepad_china_map", 0x406c40, {0xa1, 0x38, 0xec, 0x88, 0x00, 0xc7, 0x05, 0xcc}};
const Site kMapToCity{"gamepad_map_to_city", 0x406cc0, {0x83, 0x3d, 0x38, 0xec, 0x88, 0x00, 0x01, 0x75}};
// Original WM_CHAR overlay shortcuts call this with (sidebar category, overlay ID).
const Site kOverlayHotkey{"gamepad_overlay_hotkey", 0x4765f0, {0x56, 0x8b, 0x74, 0x24, 0x08, 0x8a, 0x86, 0x70}};
const Site kOverlayToggle{"gamepad_overlay_toggle", 0x53a380, {0xa1, 0x94, 0xf5, 0x15, 0x01, 0x33, 0xd2, 0x8b}};
// build_submenu_draw (5b728c/5b73a9): cost(tool, 0), including the game's cost modifiers.
const Site kBuildCost{"gamepad_build_cost", 0x44cc50, {0x8b, 0x4c, 0x24, 0x04, 0x8b, 0x54, 0x24, 0x08}};
using Void_fn = void(__cdecl *)();
using Category_fn = void(__cdecl *)(int);
using Child_fn = int(__cdecl *)(int);

const Var<unsigned char> kScreen{0x10de045}, kRedraw{0x10de036}, kLeftHeld{0x10de06c};
const Var<int> kEditor{0x88ec38}, kCategoryIndex{0x115f594}, kMenu{0xa59a08}, kChoice{0x10c6f60};
const Var<int> kTool{0x88ebdc}, kWidth{0x10de008}, kHeight{0x10de004};
const Var<int> kBuilding{0x88ebd8};
const Var<int> kInformationPanel{0x88ec40};
const Var<int> kPopulationSociety{0x88ec3c};
const Var<unsigned char> kCommerceTraders{0x88f1c8};
const Var<unsigned char> kInformationToggle{0x8157dc};
const Var<unsigned char> kSummaryActive{0x1e4faa0};
const Var<int> kOverlay{0x115f738}, kLastOverlay{0x115f73c};
const Var<DWORD> kDropdown{0xa59a48};
const Var<int> kMapSelected{0xc5d0d8}, kMapSelected2{0x82b7cc};
const Var<int> kSidebarX{0x13f8e0c}, kNoSidebar{0x13f8e20};
const Var<int> kLineHeight{0x10c72c8};
const Var<int> kCursorValid{0x101d0b4}, kCursorX{0x101d0b8}, kCursorY{0x101d0bc}, kCursorOffset{0x101d0c8};
const Var<int> kClip[] = {{0x10c7318}, {0x10c731c}, {0x10c7320}, {0x10c7324}};
constexpr DWORD kMenus = 0x821164, kAvailable = 0xa610c4, kCategories = 0x1312470;
constexpr DWORD kVariant = 0x88ec0c; // 11 words through 0x88ec34
constexpr DWORD kMaterial = 0xc0555c, kMonument = 0x88ebc0;

core::diag::Feature g_feature{"gamepad building selection (games/emperor/build_selection)"};
gp::Chords g_chords;
bool g_attached = false, g_on = true, g_visible = false;
bool g_pickReady = false, g_pickPending = false;
bool g_informationReady = false;
bool g_summaryReady = false, g_mapReady = false;
bool g_goalsReady = false, g_messagesReady = false;
bool g_mapBackReady = false;
bool g_overlayReady = false;
std::string g_overlayName;
ULONGLONG g_overlayUntil = 0;
ULONGLONG g_buildUntil = 0;
int g_noticeOverlay = -1;
int g_category = -1, g_index = -1, g_actualTool = 0;
int g_reportCategory = -1, g_reportView = 0;
std::vector<bc::Entry> g_entries;
std::array<bc::Entry, 11> g_last{};
std::array<int, 13> g_variant{};
std::string g_name;
core::diag::Restore *g_restore = nullptr;

int Table(DWORD table, int menu, int slot)
{
    return *core::site::At<int>(table + static_cast<DWORD>((menu * 32 + slot - 1) * 4));
}
int Tool(int menu, int slot) { return Table(kMenus, menu, slot); }
bool Available(int menu, int slot)
{
    if (menu == 7 || menu == 19) {
        // The second pass of 403920 treats partner ordinals as building IDs and
        // can overwrite their flags. Native menu traversal (402915) checks them again.
        const int partner = Tool(menu, slot) - 1;
        if (partner < 0 || partner >= 22 || !Function<bool(__cdecl *)(int)>(kTradeOpen)(partner)) return false;
        return Function<bool(__cdecl *)(int, int)>(kTradeKind)(partner, menu);
    }
    return Table(kAvailable, menu, slot) != 0;
}
int Child(int menu, int tool)
{
    return menu == 7 || menu == 19 || menu == 17 ? -1 : Function<Child_fn>(kChild)(tool);
}
const bc::Reader kReader{&Tool, &Available, &Child};

std::array<int, 13> Variant()
{
    std::array<int, 13> out{};
    for (int i = 0; i < 11; ++i) out[i] = *core::site::At<int>(kVariant + i * 4);
    out[11] = *core::site::At<int>(kMaterial);
    out[12] = *core::site::At<int>(kMonument);
    return out;
}
bool City()
{
    return (*kScreen == 1 || *kScreen == 7) && *kEditor == 0 && !*kLeftHeld &&
           !core::ui::IsOpen() && !emperor::options_window::IsOpen() &&
           core::display::GameWindow() != nullptr && GetForegroundWindow() == core::display::GameWindow();
}
bool Enabled() { return g_on && !core::diag::autorun::Requested(); }
bool ScrollAllowed()
{
    return *kScreen == 1 && *kEditor == 0 && !core::ui::IsOpen() && !emperor::options_window::IsOpen();
}
bool CursorOverCity()
{
    if (!ScrollAllowed()) return false;
    HWND window = core::display::GameWindow();
    POINT p{};
    RECT client{};
    if (!window || !GetCursorPos(&p) || !ScreenToClient(window, &p) || !GetClientRect(window, &client) || !PtInRect(&client, p)) return false;
    p = core::display::ClientToMode(p);
    const int right = *kNoSidebar == 0 ? *kSidebarX : *kWidth;
    return p.x >= 0 && p.x < right && p.y >= 40 && p.y < *kHeight;
}
bool ZoomAllowed() { return CursorOverCity() && !*kLeftHeld; }
bool PrimaryIsRight()
{
    bool result = false;
    core::diag::Guarded(g_feature, [](void *p) {
        *static_cast<bool *>(p) = *kTool == 0 && *kBuilding == 0 && CursorOverCity();
    }, &result);
    return result;
}
void Navigate(int dx, int dy);
void FireCommand(void *p)
{
    if (!Enabled() || !core::diag::Enabled(g_feature)) return;
    const auto command = *static_cast<gp::Command *>(p);
    switch (command) {
    case gp::Command::GamepadHelp:
        co::options_host::OpenHelp(&emperor::options_window::DrawGamepadHelp);
        return;
    case gp::Command::Escape: {
        // Enter through our window subclass too: modal options/pause and the debug panel consume Esc there.
        const HWND window = core::display::GameWindow();
        const LPARAM key = 1 | (static_cast<LPARAM>(MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC)) << 16);
        if (window) {
            PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, key);
            PostMessageW(window, WM_KEYUP, VK_ESCAPE, key | static_cast<LPARAM>(0xc0000000u));
        }
        return;
    }
    case gp::Command::CitySummary: if (g_summaryReady) OpenOverview(false); return;
    case gp::Command::ChinaMap: if (g_mapReady && g_summaryReady) OpenOverview(true); return;
    case gp::Command::MissionGoals: if (g_goalsReady) OpenCityDialog(false); return;
    case gp::Command::Messages: if (g_messagesReady) OpenCityDialog(true); return;
    case gp::Command::ToggleOverlay: if (g_overlayReady) StepOverlay(0); return;
    case gp::Command::OverlayPrevious: if (g_overlayReady) StepOverlay(-1); return;
    case gp::Command::OverlayNext: if (g_overlayReady) StepOverlay(1); return;
    case gp::Command::NavUp: Navigate(0, -1); return;
    case gp::Command::NavDown: Navigate(0, 1); return;
    case gp::Command::NavLeft: Navigate(-1, 0); return;
    case gp::Command::NavRight: Navigate(1, 0); return;
    case gp::Command::InformationPrevious: if (g_informationReady) StepInformation(-1); return;
    case gp::Command::InformationNext: if (g_informationReady) StepInformation(1); return;
    case gp::Command::MinistryReligion: if (g_informationReady) OpenInformation(7); return;
    case gp::Command::MinistryWorkforce: if (g_informationReady) OpenInformation(2); return;
    case gp::Command::MinistryCommerce: if (g_informationReady) OpenInformation(3); return;
    default: break;
    }
    if ((*kScreen != 1 && *kScreen != 7) || *kEditor != 0 || core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
    unsigned character = 0;
    switch (command) {
    case gp::Command::Pause: character = 'p'; break;
    case gp::Command::Slower: character = '['; break;
    case gp::Command::Faster: character = ']'; break;
    case gp::Command::MapLeft:
    case gp::Command::MapRight:
    case gp::Command::MapNorth:
        if (*kScreen == 1 && !*kLeftHeld)
            core::input::keys::Invoke(command == gp::Command::MapLeft ? "rotate_map_left" :
                                      command == gp::Command::MapRight ? "rotate_map_right" : "rotate_map_north");
        break;
    case gp::Command::Pick: if (g_pickReady && City() && *kScreen == 1) g_pickPending = true; break;
    case gp::Command::Rotate:
        if (*kScreen == 1 && (*kTool != 0 || *kBuilding != 0)) core::input::keys::Invoke("rotate_building");
        break;
    default: break;
    }
    if (character) core::display::SendToGame(WM_CHAR, character, 1);
}
void Command(gp::Command command)
{
    core::diag::Guarded(g_feature, &FireCommand, &command);
}
bool SecondaryAction()
{
    return Enabled() && g_mapBackReady && core::diag::Enabled(g_feature) && BackFromMap();
}
bool DialogOpen()
{
    if (core::ui::IsOpen() || emperor::options_window::IsOpen()) return true;
    // The army and hero views are still city screens for mouse-wheel zoom.
    return *kScreen != 1 && *kScreen != 0x48 && *kScreen != 0x49;
}
const gp::Context kInputContext{&Enabled, &ScrollAllowed, &Command, &ZoomAllowed, &PrimaryIsRight, &SecondaryAction,
                                &DialogOpen};
void Hide()
{
    if (g_buildUntil) *kRedraw = 1;
    g_buildUntil = 0;
    g_visible = false;
    g_name.clear();
}
void ShowBuildNotice(ULONGLONG now)
{
    g_buildUntil = now + 3000;
    g_overlayUntil = 0;
    *kRedraw = 1;
}
void Navigate(int dx, int dy)
{
    OnCursorNavigated(emperor::navigation::Move(dx, dy));
}

bool Select(const bc::Entry &entry)
{
    Function<Void_fn>(kRefresh)();
    if (entry.menu < 0 || entry.menu >= 48 || entry.slot < 1 || entry.slot > 32 ||
        Tool(entry.menu, entry.slot) != entry.tool || !Available(entry.menu, entry.slot)) return false;
    int tradeCity = -1;
    if (entry.menu == 7 || entry.menu == 19) {
        tradeCity = Function<int(__cdecl *)(int)>(kTradeCity)(entry.tool - 1);
        if (tradeCity < 0 || tradeCity >= 22) return false;
    }
    // Both are callback arguments stored by the original button handler. Put them back after our call.
    auto &context = *g_restore;
    if (!context.Set(kMenu.ptr(), entry.menu) || !context.Set(kChoice.ptr(), entry.slot)) return false;
    Function<Void_fn>(kChoose)();
    context.Undo();
    g_actualTool = *kTool;
    g_variant = Variant();
    g_name = emperor::options_original::GameText(28, g_actualTool);
    if (g_actualTool == 23) g_name = emperor::options_original::GameText(68, 30); // Clear Land, not internal "Dig"
    if (tradeCity >= 0) {
        const auto *city = core::site::At<void>(0xc07b80 + tradeCity * 0x3c00);
        const char *name = Function<const char *(__thiscall *)(const void *)>(kCityName)(city);
        if (name && *name) { g_name += " - "; g_name += name; }
    }
    g_visible = g_actualTool != 0;
    if (g_visible) ShowBuildNotice(GetTickCount64());
    *kRedraw = 1;
    core_log("emperor: gamepad: category %d, menu %d slot %d, tool %d", g_category, entry.menu, entry.slot, g_actualTool);
    return g_visible;
}

bool LoadCategory(int category)
{
    if (category < 0 || category >= 11 || !*core::site::At<unsigned char>(kCategories + category)) return false;
    // Same preparation as a category button. Start in the city so no original popup is opened.
    Function<Void_fn>(kCancel)();
    Function<Category_fn>(kCategory)(category);
    g_entries = bc::Read(kReader);
    g_category = category;
    g_index = bc::Find(g_entries, g_last[category]);
    if (g_index < 0 && !g_entries.empty()) g_index = 0;
    return !g_entries.empty();
}
void Remember()
{
    if (g_category >= 0 && g_category < 11 && g_index >= 0 && g_index < static_cast<int>(g_entries.size())) {
        g_last[g_category] = g_entries[g_index];
    }
}
std::vector<bc::Entry> ReadCategory(int category)
{
    // Probe before cancelling placement, so a boundary/empty category cannot disturb the current tool.
    const int original = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
    Function<Category_fn>(kPrepare)(category);
    Function<Void_fn>(kRefresh)();
    auto entries = bc::Read(kReader);
    Function<Category_fn>(kPrepare)(original);
    Function<Void_fn>(kRefresh)();
    return entries;
}
bool ActivateEntry(int category, const std::vector<bc::Entry> &entries, int index)
{
    const auto target = entries[index];
    const bool active = g_visible && *kTool != 0 && *kTool == g_actualTool && *kCategoryIndex == category &&
                        g_category == category && g_index >= 0 && g_index < static_cast<int>(g_entries.size()) &&
                        g_entries[g_index] == target && Variant() == g_variant;
    if (active) {
        g_entries = entries;
        g_index = index;
        ShowBuildNotice(GetTickCount64());
        Remember();
        return true;
    }
    if (!LoadCategory(category)) return false;
    g_index = bc::Find(g_entries, target);
    if (g_index < 0 || !Select(g_entries[g_index])) return false;
    Remember();
    return true;
}
bool ActivateCategory(int category, bool requirePrevious = false)
{
    if (!*core::site::At<unsigned char>(kCategories + category)) return false;
    const auto entries = ReadCategory(category);
    if (entries.empty()) return false;
    const int previous = bc::Find(entries, g_last[category]);
    if (requirePrevious && previous < 0) return false;
    return ActivateEntry(category, entries, previous < 0 ? 0 : previous);
}
void StepCategory(int delta)
{
    const int start = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
    Remember();
    for (int c = start + delta; c >= 0 && c < 11; c += delta) {
        if (ActivateCategory(c)) return;
    }
    // At an end, activate the nearest available endpoint instead of ignoring the press or wrapping.
    for (int c = start; c >= 0 && c < 11; c -= delta) if (ActivateCategory(c)) return;
}
void StepBuilding(int delta)
{
    const int c = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
    if (!*core::site::At<unsigned char>(kCategories + c)) return;
    const bool continuing = g_visible && g_category == c && *kTool == g_actualTool;
    const auto previous = continuing && g_index >= 0 ? g_entries[g_index] : g_last[c];
    // Rebuild to catch an era/mission change or a just-completed unique monument.
    const auto entries = ReadCategory(c);
    if (entries.empty()) return;
    const int found = bc::Find(entries, previous);
    const int last = static_cast<int>(entries.size()) - 1;
    const int next = found >= 0 ? std::clamp(found + delta, 0, last) : (delta > 0 ? 0 : last);
    ActivateEntry(c, entries, next);
}
void Shortcut(int menu, int slot, int tool)
{
    Remember();
    Hide();
    // Keep the category as it was. Quick tools do not replace the per-category remembered building.
    Function<Void_fn>(kCancel)();
    if (Select(bc::Entry{menu, slot, tool})) g_index = -1;
}

struct InformationCall { int delta; core::diag::Restore &restore; int category = -1; };
int InformationPanel(int category) { return *core::site::At<int>(kInformationMap.address + category * 4); }
int InformationViewCount(int category) { return category == 0 || category == 3 ? 2 : 1; }
int InformationView(int category)
{
    return category == 0 ? (*kPopulationSociety != 0) : category == 3 ? (*kCommerceTraders != 0) : 0;
}
void SelectInformationView(int category, int view)
{
    if (InformationView(category) == view) return;
    // Use the buttons' handlers, including their graph/list cache rebuilds. No synthetic mouse click.
    if (category == 0) Function<Void_fn>(kPopulationView)();
    else if (category == 3) Function<Void_fn>(kCommerceView)();
}
void RememberReport()
{
    if (*kScreen != 7 || *kInformationPanel <= 0) return;
    for (int c = 0; c < 11; ++c) {
        if (InformationPanel(c) != *kInformationPanel) continue;
        g_reportCategory = c;
        g_reportView = InformationView(c);
        return;
    }
}
void Information(void *data)
{
    auto &call = *static_cast<InformationCall *>(data);
    const bool direct = call.category >= 0;
    if ((direct ? call.category > 10 : (call.delta != -1 && call.delta != 1)) || (*kScreen != 1 && *kScreen != 7) || *kEditor != 0 ||
        *kLeftHeld || core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
    const bool open = *kScreen == 7;
    int start = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
    const auto available = [](int c) {
        const int panel = InformationPanel(c);
        return panel > 0 && panel <= 13 && *core::site::At<unsigned char>(kCategories + c);
    };
    if (direct && !available(call.category)) return;
    RememberReport();
    if (g_reportCategory >= 0 && available(g_reportCategory)) start = g_reportCategory;
    // Subviews sit next to their parent report. Read native state so mouse-selected views participate too.
    const int currentView = InformationView(start);
    int category = direct ? call.category : -1;
    const int nextView = currentView + call.delta;
    if (!direct && open && available(start) && nextView >= 0 && nextView < InformationViewCount(start)) category = start;
    if (category < 0) for (int c = start + (open ? call.delta : 0); c >= 0 && c < 11; c += call.delta)
        if (available(c)) { category = c; break; }
    if (category < 0) {
        for (int c = start - (open ? 0 : call.delta); c >= 0 && c < 11; c -= call.delta)
            if (available(c)) { category = c; break; }
    }
    if (category < 0) return;
    const int panel = InformationPanel(category);
    const int view = direct ? 0 : !open && category == g_reportCategory ? g_reportView
                   : open && category == start ? std::clamp(nextView, 0, InformationViewCount(category) - 1)
                   : open && call.delta < 0 ? InformationViewCount(category) - 1 : 0;
    if (open && (direct || category == start) && *kInformationPanel == panel) {
        SelectInformationView(category, view);
        RememberReport();
        *kRedraw = 1;
        return;
    }
    Remember();
    Function<Void_fn>(kCancel)();
    Function<Category_fn>(kCategory)(category);
    // Native category switching does this around 0x53aad8. Otherwise an open info icon toggles closed.
    if (!call.restore.Set(kChoice.ptr(), panel) || !call.restore.Set(kInformationToggle.ptr(), static_cast<unsigned char>(0))) return;
    Function<Category_fn>(kOpenInformation)(panel);
    call.restore.Undo();
    *kInformationToggle = 1;
    SelectInformationView(category, view);
    RememberReport();
    g_pickPending = false;
    Hide();
    core_log("emperor: gamepad information: category %d, panel %d, view %d", category, panel, view);
}

void Pick(void *)
{
    if (!g_pickReady || !City() || !CursorOverCity() || !*kCursorValid) return;
    const std::int64_t tile = static_cast<std::int64_t>(*kCursorY) * 228 + *kCursorX + *kCursorOffset;
    if (tile < 0 || tile >= 228 * 228) return;
    const int id = *core::site::At<short>(0xfc3750 + static_cast<DWORD>(tile) * 2);
    if (id <= 0) return; // bare ground and terrain tools are not building instances
    void *list = core::site::At<void>(0x8c7634);
    const int count = Function<int(__thiscall *)(void *)>(kBuildingCount)(list);
    if (count < 1 || count > 32768 || id >= count) return;
    auto **holder = Function<unsigned char **(__thiscall *)(void *, int)>(kBuildingGet)(list, id);
    if (!holder || !*holder || (*holder)[4] == 0) return;
    const int type = *reinterpret_cast<const short *>(*holder + 0x14);
    if (type <= 0 || type > 268) return;
    const int original = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
    int category = -1;
    bc::Entry found;
    for (int step = 0; step < 11; ++step) {
        const int c = (original + step) % 11;
        if (!*core::site::At<unsigned char>(kCategories + c)) continue;
        // Same temporary category preparation used by the game's availability test at 0x403a80.
        Function<Category_fn>(kPrepare)(c);
        Function<Void_fn>(kRefresh)();
        const auto entries = bc::Read(kReader);
        const int index = bc::FindTool(entries, type);
        if (index >= 0) { category = c; found = entries[index]; break; }
    }
    Function<Category_fn>(kPrepare)(original);
    Function<Void_fn>(kRefresh)();
    if (category < 0) return; // unavailable/unique/trade-partner objects leave the current tool intact
    Remember();
    if (!LoadCategory(category)) return;
    g_index = bc::Find(g_entries, found);
    if (g_index >= 0 && Select(g_entries[g_index])) Remember();
}

void Loop(void *)
{
    if (g_on && g_informationReady) RememberReport();
    gp::Update(); // also serviced by the window's timer on menus and inside modal message loops
    const auto now = GetTickCount64();
    const bool allowed = g_on && City() && !core::diag::autorun::Requested();
    const auto state = gp::CurrentState();
    if (g_visible && (!g_on || *kTool != g_actualTool || Variant() != g_variant || (*kScreen != 1 && *kScreen != 7))) Hide();
    if ((g_buildUntil && now >= g_buildUntil) || (g_overlayUntil && now >= g_overlayUntil)) {
        if (now >= g_buildUntil) g_buildUntil = 0;
        if (now >= g_overlayUntil) g_overlayUntil = 0;
        *kRedraw = 1;
    }
    const bool held = g_chords.Held();
    const auto command = g_chords.Update(state, allowed, now);
    if (allowed && !held && g_chords.Held() && g_visible) ShowBuildNotice(now);
    switch (command) {
    case gp::Command::CategoryPrevious: StepConstruction(true, -1); break;
    case gp::Command::CategoryNext: StepConstruction(true, 1); break;
    case gp::Command::BuildingPrevious: StepConstruction(false, -1); break;
    case gp::Command::BuildingNext: StepConstruction(false, 1); break;
    case gp::Command::Road: Shortcut(2, 1, 22); break;
    case gp::Command::Roadblock: Shortcut(2, 2, 126); break;
    case gp::Command::Clear: Shortcut(1, 1, 23); break;
    default: break;
    }
}

std::string Fit(co::Painter &p, std::string text, int width, co::Font font)
{
    if (p.TextWidth(text.c_str(), font) <= width) return text;
    while (!text.empty() && p.TextWidth((text + "...").c_str(), font) > width) text.pop_back();
    return text + "..."; // game strings use a single-byte atlas encoding
}
void PaintNotices(co::Painter &p, int right, ULONGLONG now)
{
    const bool overlayNotice = !g_overlayName.empty() && now < g_overlayUntil && *kOverlay == g_noticeOverlay;
    const bool building = g_visible && !g_name.empty() && *kTool == g_actualTool && now < g_buildUntil;
    if (overlayNotice) {
        const int maxWidth = std::min(360, right - 32);
        const auto text = Fit(p, g_overlayName, maxWidth - 24, co::Font::Normal);
        const int width = std::min(maxWidth, p.TextWidth(text.c_str(), co::Font::Normal) + 24);
        const int x = (right - width) / 2;
        p.Inset(x, 48, width, 40);
        p.Text(text.c_str(), x + 12, 58, co::Font::Normal);
    }
    if (!building) return;
    const bool standalone = g_actualTool == 22 || g_actualTool == 23 || g_actualTool == 126;
    const bool hasCategory = !standalone && g_category >= 0 && g_category < 11 &&
                             g_index >= 0 && g_index < static_cast<int>(g_entries.size());
    std::string category;
    if (hasCategory) {
        // Same category names as the native sidebar (Population..Monuments), not button tooltips.
        category = emperor::options_original::GameText(88, g_category);
    }
    const int cost = std::max(0, Function<int(__cdecl *)(int, int)>(kBuildCost)(g_actualTool, 0));
    const auto price = std::to_string(cost);
    constexpr int coinWidth = 24, nameGap = 8, priceGap = 4;
    const int priceWidth = nameGap + coinWidth + priceGap + p.TextWidth(price.c_str(), co::Font::Normal);
    const int nameWidth = p.TextWidth(g_name.c_str(), co::Font::Normal);
    const int categoryWidth = p.TextWidth(category.c_str(), co::Font::Gold);
    const int rowWidth = nameWidth + priceWidth;
    // Native menu strips have 16-pixel end/middle pieces. Keep all text and
    // size to the longer row, rounding up so the complete strip covers it.
    const int horizontalPadding = p.TextWidth("aaa", co::Font::Normal);
    constexpr int verticalPadding = 8, coinHeight = 21;
    constexpr int lineSpacing = 20;
    const int height = verticalPadding * 2 + coinHeight + (hasCategory ? lineSpacing - 3 : 0);
    const int width = (std::max(categoryWidth, rowWidth) + horizontalPadding * 2 + 15) / 16 * 16;
    const int x = (right - width) / 2;
    p.Strip(x, 48, width, height);
    if (hasCategory) {
        p.Text(category.c_str(), x + (width - categoryWidth) / 2, 48 + verticalPadding, co::Font::Gold);
    }
    const int nameY = 48 + verticalPadding + (hasCategory ? lineSpacing : 3), nameX = x + (width - rowWidth) / 2;
    p.Text(g_name.c_str(), nameX, nameY, co::Font::Normal);
    const int coinX = nameX + nameWidth + nameGap;
    p.Coins(coinX, nameY - 3);
    p.Text(price.c_str(), coinX + coinWidth + priceGap, nameY, co::Font::Normal);
}
void Draw(void *context)
{
    const auto now = GetTickCount64();
    const bool overlayNotice = !g_overlayName.empty() && now < g_overlayUntil && *kOverlay == g_noticeOverlay;
    const bool building = g_visible && *kTool == g_actualTool && now < g_buildUntil;
    if ((!building && !overlayNotice) || !g_on || *kScreen != 1 || !emperor::options_window::HasPainter() ||
        emperor::options_window::IsOpen() || core::ui::IsOpen()) return;
    const int right = *kNoSidebar == 0 ? std::min(static_cast<int>(*kWidth), static_cast<int>(*kSidebarX)) : *kWidth;
    if (right < 240 || *kHeight < 240) return;
    auto &restore = *static_cast<core::diag::Restore *>(context);
    for (const auto &clip : kClip) if (!restore.Save(clip.ptr())) return;
    if (!restore.Save(kLineHeight.ptr())) return;
    auto &p = *emperor::options_window::OnScreen();
    PaintNotices(p, right, now);
    restore.Undo();
}
} // namespace

void RegisterSettings()
{
    using namespace core::settings;
    const int i = Register(Item{"input", "gamepad", "Gamepad controls",
        "Use your gamepad to control game. Hold Menu for 1 second to see all controls.",
        Type::Bool, "on", Effect::Live, true, true, 0, 0, 0, nullptr, nullptr, nullptr, 0});
    OnChange(i, [](int, const char *value, bool) { g_on = std::strcmp(value, "off") != 0; g_chords.Reset(); gp::ResetControls(); return true; });
}
bool Attach()
{
    if (!emperor::options_window::HasPainter()) return false;
    for (const Site *s : {&kCategory, &kChoose, &kCancel, &kChild, &kRefresh, &kPrepare,
                          &kTradeOpen, &kTradeKind, &kTradeCity, &kCityName, &kBuildCost}) {
        if (!Matches(*s)) {
            core_log("emperor: gamepad: not attached: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            return false;
        }
    }
    g_attached = true;
    g_pickReady = true;
    for (const Site *s : {&kPrepare, &kBuildingGet, &kBuildingCount, &kBuildingMapRead}) {
        if (!Matches(*s)) {
            g_pickReady = false;
            core_log("emperor: gamepad pick disabled: %s does not match", s->name);
        }
    }
    gp::Configure(&kInputContext);
    g_informationReady = Matches(kOpenInformation) && Matches(kInformationMap) && Matches(kPopulationView) &&
                         Matches(kCommerceView) && Matches(kCommerceObject) && Matches(kCommerceViewState);
    g_summaryReady = Matches(kSummary);
    g_goalsReady = Matches(kMissionGoals);
    g_messagesReady = Matches(kMessages) && Matches(kMessagesOpen);
    if (!g_goalsReady || !g_messagesReady) core_log("emperor: gamepad goals/messages shortcuts partially disabled: native sites do not match");
    g_mapReady = Matches(kChinaMap);
    g_mapBackReady = Matches(kMapToCity);
    if (!g_mapBackReady) core_log("emperor: gamepad B map return disabled: native site does not match");
    g_overlayReady = Matches(kOverlayHotkey) && Matches(kOverlayToggle);
    if (!g_overlayReady) core_log("emperor: gamepad overlay shortcuts disabled: native sites do not match");
    if (!g_summaryReady || !g_mapReady) core_log("emperor: gamepad overview shortcuts partially disabled: native sites do not match");
    if (!g_informationReady) core_log("emperor: gamepad information cycling disabled: native sites do not match");
    core_log("emperor: gamepad controls attached (XInput 1.4, sticks, A/B, RT+D-pad/X/Y/B)");
    return true;
}
void OnLoop()
{
    if (g_attached && core::diag::Enabled(g_feature)) {
        core::diag::Restore restore;
        g_restore = &restore;
        if (!core::diag::Guarded(g_feature, &Loop, nullptr, &restore)) Hide();
        g_restore = nullptr;
    }
}
void OnPresent(unsigned long caller)
{
    if (caller != 0x47693f && g_attached && core::diag::Enabled(g_feature)) {
        core::diag::Restore restore;
        core::diag::Guarded(g_feature, &Draw, &restore, &restore);
    }
}
void AfterLoop()
{
    emperor::navigation::AfterGamePass(Enabled() && gp::CurrentState().connected);
    if (!g_pickPending) return;
    g_pickPending = false;
    if (g_attached && core::diag::Enabled(g_feature)) {
        core::diag::Restore restore;
        g_restore = &restore;
        if (!core::diag::Guarded(g_feature, &Pick, nullptr, &restore)) Hide();
        g_restore = nullptr;
    }
}
void OnCursorNavigated(bool moved)
{
    if (!moved) return;
    core::diag::Guarded(g_feature, [](void *) {
        // Never close the dialog containing the target: city_cancel_tool also changes the screen.
        if (*kScreen == 1 && (*kTool != 0 || *kBuilding != 0)) {
            Function<Void_fn>(kCancel)();
            g_pickPending = false;
            Hide();
        }
    }, nullptr);
}
void StepInformation(int delta)
{
    core::diag::Restore restore;
    InformationCall call{delta, restore};
    core::diag::Guarded(g_feature, &Information, &call, &restore);
}
void OpenInformation(int category)
{
    if (category < 0 || category > 10) return;
    core::diag::Restore restore;
    InformationCall call{0, restore, category};
    core::diag::Guarded(g_feature, &Information, &call, &restore);
}
void StepConstruction(bool category, int delta)
{
    struct Call { bool category; int delta; } call{category, delta};
    core::diag::Restore restore;
    auto *previous = g_restore;
    g_restore = &restore;
    core::diag::Guarded(g_feature, [](void *data) {
        const auto &call = *static_cast<Call *>(data);
        if ((call.delta != -1 && call.delta != 1) || (*kScreen != 1 && *kScreen != 7) || *kEditor != 0 ||
            *kLeftHeld || core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
        if (*kScreen == 7 || (*kTool == 0 && *kBuilding == 0)) {
            RememberReport();
            // Reports share the native sidebar index with construction.
            const int current = std::clamp(static_cast<int>(*kCategoryIndex), 0, 10);
            if (g_category >= 0 && g_category != current && ActivateCategory(g_category, true)) return;
            if (ActivateCategory(current)) return;
        }
        if (call.category) StepCategory(call.delta);
        else StepBuilding(call.delta);
    }, &call, &restore);
    g_restore = previous;
}
void DrawNoticesForTest(co::Painter &painter, int right, unsigned long long now)
{
    PaintNotices(painter, right, now);
}
void OpenCityDialog(bool messages)
{
    core::diag::Guarded(g_feature, [](void *data) {
        const bool messages = *static_cast<bool *>(data);
        if ((*kScreen != 1 && *kScreen != 7) || *kEditor != 0 || *kLeftHeld ||
            core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
        Remember();
        Function<Void_fn>(kCancel)();
        g_pickPending = false;
        Hide();
        Function<Void_fn>(messages ? kMessages : kMissionGoals)();
    }, &messages);
}
void OpenOverview(bool map)
{
    core::diag::Guarded(g_feature, [](void *data) {
        const bool map = *static_cast<bool *>(data);
        const bool summary = *kScreen == 8 && *kSummaryActive;
        if ((*kScreen != 1 && *kScreen != 7 && !summary) || *kEditor != 0 || *kLeftHeld ||
            core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
        if (summary && !map) return; // opening an already visible overview must not toggle it closed
        Remember();
        if (summary) Function<Void_fn>(kSummary)(); // dismiss its native object before leaving it
        Function<Void_fn>(kCancel)();
        Function<Void_fn>(map ? kChinaMap : kSummary)();
        g_pickPending = false;
        Hide();
    }, &map);
}
void StepOverlay(int delta)
{
    core::diag::Guarded(g_feature, [](void *data) {
        const int delta = *static_cast<int *>(data);
        if (delta < -1 || delta > 1 || *kScreen != 1 || *kEditor != 0 || *kLeftHeld ||
            core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
        // The actual keyboard-accessible overlays, in menu order. 22 is the water-table shortcut;
        // 23..26 use religion names from group 59 rather than the ordinary group 14.
        struct Overlay { int category, id; };
        static constexpr Overlay overlays[] = {
            {0, 1}, {0, 2}, {1, 3}, {1, 22}, {2, 4}, {3, 5},
            {4, 6}, {4, 7}, {4, 8}, {4, 9}, {5, 10}, {5, 20},
            {6, 13}, {6, 14}, {6, 15}, {6, 12}, {6, 11},
            {7, 23}, {7, 24}, {7, 25}, {7, 26}, {8, 17}, {9, 18}, {9, 19}
        };
        if (delta == 0) Function<Void_fn>(kOverlayToggle)();
        else {
            constexpr int count = static_cast<int>(std::size(overlays));
            const int current = *kOverlay ? *kOverlay : *kLastOverlay;
            int start = delta > 0 ? -1 : count;
            for (int i = 0; i < count; ++i) if (overlays[i].id == current) { start = i; break; }
            const auto activate = [](const Overlay &entry) {
                if (!*core::site::At<unsigned char>(kCategories + entry.category)) return false;
                // Selecting the visible overlay again would toggle it off in the native handler.
                if (*kOverlay != entry.id) Function<void(__cdecl *)(int, int)>(kOverlayHotkey)(entry.category, entry.id);
                return *kOverlay == entry.id;
            };
            bool selected = false;
            for (int i = start + delta; i >= 0 && i < count; i += delta) {
                const auto &entry = overlays[i];
                if (activate(entry)) { selected = true; break; }
            }
            if (!selected) for (int i = start; i >= 0 && i < count; i -= delta)
                if (activate(overlays[i])) { selected = true; break; }
            if (!selected) return;
        }
        g_noticeOverlay = *kOverlay;
        const int id = g_noticeOverlay;
        g_overlayName = id >= 23 && id <= 26 ? emperor::options_original::GameText(59, id - 22)
                                            : emperor::options_original::GameText(14, std::clamp(id, 0, 22));
        g_overlayUntil = GetTickCount64() + 3000;
        g_buildUntil = 0;
        *kRedraw = 1;
    }, &delta);
}
bool BackFromMap()
{
    bool handled = false;
    core::diag::Guarded(g_feature, [](void *data) {
        // A selected city/army owns the map's contextual panel: let the native right click dismiss it first.
        if (*kScreen != 0x14 || *kEditor != 0 || *kDropdown != 0 || *kMapSelected != 0 || *kMapSelected2 != -1 ||
            core::ui::IsOpen() || emperor::options_window::IsOpen()) return;
        Function<Void_fn>(kMapToCity)();
        *static_cast<bool *>(data) = true;
    }, &handled);
    return handled;
}
} // namespace emperor::build_selection
