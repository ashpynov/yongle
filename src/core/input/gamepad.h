// XInput polling and RT chords. Game thread only; no game addresses or SDL dependency.
#pragma once

#include <cstdint>
#include <span>

namespace core::input::gamepad {

enum Button : unsigned { Up = 1, Down = 2, Left = 4, Right = 8, Menu = 0x10, View = 0x20,
                         LeftStick = 0x40, RightStick = 0x80, LB = 0x100, RB = 0x200,
                         A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000 };
struct State {
    bool connected = false;
    unsigned buttons = 0;
    unsigned char rightTrigger = 0;
    short leftX = 0, leftY = 0, rightX = 0, rightY = 0;
    unsigned char leftTrigger = 0;
};
// First connected XInput slot; keep it until disconnected. Scans missing devices at most once a second.
State Poll(std::uint64_t now);
void Shutdown(); // not from DllMain
void LostFocus(); // game window's WM_KILLFOCUS / WM_ACTIVATEAPP(false)
using Reader = bool (*)(unsigned slot, State *out);
using Rumbler = void (*)(unsigned slot, unsigned short left, unsigned short right);
void SetReaderForTest(Reader reader, Rumbler rumbler = nullptr); // nullptr restores XInput

enum class Command { None, CategoryPrevious, CategoryNext, BuildingPrevious, BuildingNext, Road, Roadblock, Clear,
                     LeftMouse, RightMouse, Pause, Slower, Faster, Pick, NavUp, NavDown, NavLeft, NavRight, Rotate,
                     InformationPrevious, InformationNext, Escape, CitySummary, ChinaMap,
                     ToggleOverlay, OverlayPrevious, OverlayNext, MapLeft, MapRight, MapNorth, GamepadHelp,
                     MissionGoals, Messages, MinistryReligion, MinistryWorkforce, MinistryCommerce };
struct Binding {
    unsigned buttons;
    bool rt;
    Command command;
    bool lt = false;
};
using ActionMask = std::uint64_t;
constexpr ActionMask Action(Command command) { return ActionMask{1} << static_cast<unsigned>(command); }
struct Resolved {
    ActionMask actions = 0;
    unsigned consumed = 0; // primary buttons owned by a longer chord (not mouse clicks)
    ActionMask suppressed = 0, held = 0; // action masks; held ignores modifiers until primary buttons are released
};
// Among overlapping matches, only the most specific bindings win. Shared RT alone is not a conflict.
Resolved Resolve(std::span<const Binding> bindings, unsigned buttons, bool rt, bool lt = false);
Resolved ResolveDefault(unsigned buttons, bool rt, bool lt = false);

enum Mouse : unsigned { LeftMouse = 1, RightMouse = 2, MiddleMouse = 4 };
struct Frame {
    double dx = 0, dy = 0; // reference pixels, at a 1080-pixel-high client
    unsigned mouse = 0, arrows = 0; // desired held states, not repeated clicks
    ActionMask events = 0;
    int wheel = 0; // notches, positive scrolls up or zooms in
};
class Controls {
public:
    Frame Update(const State &state, bool allowed, bool scrollAllowed, std::uint64_t now, bool dialog = false);
    void Reset();
private:
    bool armed_ = false, trigger_ = false, leftTrigger_ = false, rightBlocked_ = false;
    unsigned arrows_ = 0, focus_ = 0;
    ActionMask blocked_ = 0, previousActions_ = 0, speed_ = 0, navigation_ = 0;
    int wheel_ = 0, turn_ = 0;
    std::uint64_t helpAt_ = 0;
    std::uint64_t last_ = 0, wheelAt_ = 0, speedAt_ = 0, navigationAt_ = 0;
};

// Optional game context. Without it, automatic mouse/key input stays off (e.g. DLL offline tests).
struct Context {
    bool (*enabled)();
    bool (*scrollAllowed)();
    void (*command)(Command) = nullptr;
    bool (*zoomAllowed)() = nullptr;
    bool (*primaryIsRight)() = nullptr; // decide on A down; retain until A is released
    bool (*secondaryAction)() = nullptr; // B down: true consumes this press instead of right mouse, until release
    bool (*dialogOpen)() = nullptr; // right stick sends wheel notches anywhere in a dialog
};
void Configure(const Context *context); // kept for the run, game thread
using KeySink = void (*)(unsigned vk, bool down);
void SetWindow(void *window, KeySink keys); // an HWND; starts a message-pump timer, including on menus
void Update(); // also from the game loop; never blocks for rumble
State CurrentState();
// SendInput's tag is observed when its left-button messages reach the game window.
constexpr std::uintptr_t kMouseInputTag = 0x59474c45;
void ObserveLeftButton(bool down, std::uintptr_t extraInfo);
// Identifies the latest gamepad left press through its release; zero after physical mouse input or reset.
std::uint64_t LeftClickToken();
bool Held(unsigned vk); // virtual arrow state, merged with native keyboard polls
void ResetControls(); // releases only inputs owned by this module; cancels connection rumble
struct OutputSystem {
    std::uint64_t (*now)();
    bool (*active)(void *window);
    void (*move)(void *window, double dx, double dy);
    bool (*mouse)(unsigned button, bool down);
    void (*wheel)(int notches) = nullptr;
};
// Replaces OS output for offline tests; no timer or real input is generated. nullptr restores Windows.
void SetOutputForTest(const OutputSystem *system);
class Chords {
public:
    // Disallowed contexts require neutral controls before rearming (also after reconnection).
    Command Update(const State &state, bool allowed, std::uint64_t now);
    void Reset();
    bool Held() const { return trigger_; }
private:
    bool armed_ = false, trigger_ = false;
    unsigned previous_ = 0, direction_ = 0;
    std::uint64_t repeatAt_ = 0;
    unsigned focus_ = 0;
};

} // namespace core::input::gamepad
