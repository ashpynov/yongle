#include "core/input/gamepad.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <algorithm>
#include <bit>
#include <cmath>

namespace core::input::gamepad {
namespace {
using GetState = DWORD(WINAPI *)(DWORD, XINPUT_STATE *);
using SetState = DWORD(WINAPI *)(DWORD, XINPUT_VIBRATION *);
HMODULE g_module = nullptr;
GetState g_getState = nullptr;
SetState g_setState = nullptr;
bool g_tried = false;
Reader g_reader = nullptr;
Rumbler g_rumbler = nullptr;
int g_slot = -1;
std::uint64_t g_scanAt = 0;
unsigned g_focus = 0;
bool g_rumbling = false;
std::uint64_t g_rumbleAt = 0;
int g_motor = -1;
HWND g_window = nullptr;
UINT_PTR g_timer = 0;
KeySink g_keys = nullptr;
const Context *g_context = nullptr;
Controls g_controls;
State g_state;
unsigned g_mouse = 0, g_arrows = 0;
std::uint64_t g_leftClickSerial = 0, g_leftClickToken = 0;
bool g_primaryHeld = false, g_primaryRight = false;
bool g_secondaryHeld = false, g_secondaryConsumed = false;
std::uint64_t g_arrowRepeat[4]{};
double g_carryX = 0, g_carryY = 0;
bool g_updating = false;
const OutputSystem *g_output = nullptr;

void Motor(int value)
{
    if (g_slot < 0 || value == g_motor) return;
    g_motor = value;
    if (g_reader) {
        if (g_rumbler) g_rumbler(static_cast<unsigned>(g_slot), static_cast<unsigned short>(value), static_cast<unsigned short>(value));
    }
    else if (g_setState) {
        XINPUT_VIBRATION vibration{static_cast<WORD>(value), static_cast<WORD>(value)};
        g_setState(static_cast<DWORD>(g_slot), &vibration);
    }
}
void StopRumble()
{
    g_rumbling = false;
    if (g_motor > 0) Motor(0);
}
void Rumble(std::uint64_t now)
{
    if (!g_rumbling) return;
    const auto elapsed = now - g_rumbleAt;
    // Two 200 ms pulses, separated by 150 ms. Late timer passes never replay missed pulses.
    Motor(elapsed < 200 || (elapsed >= 350 && elapsed < 550) ? 32767 : 0);
    if (elapsed >= 550) g_rumbling = false;
}

bool Read(unsigned slot, State *out)
{
    if (!g_tried) {
        g_tried = true;
        g_module = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (g_module) {
            g_getState = reinterpret_cast<GetState>(GetProcAddress(g_module, "XInputGetState"));
            g_setState = reinterpret_cast<SetState>(GetProcAddress(g_module, "XInputSetState"));
        }
    }
    XINPUT_STATE native{};
    if (!g_getState || g_getState(slot, &native) != ERROR_SUCCESS) {
        return false;
    }
    *out = State{true, native.Gamepad.wButtons, native.Gamepad.bRightTrigger,
                 native.Gamepad.sThumbLX, native.Gamepad.sThumbLY, native.Gamepad.sThumbRX, native.Gamepad.sThumbRY,
                 native.Gamepad.bLeftTrigger};
    return true;
}
Command Direction(unsigned buttons)
{
    switch (buttons) {
    case Up: return Command::CategoryPrevious;
    case Down: return Command::CategoryNext;
    case Left: return Command::BuildingPrevious;
    case Right: return Command::BuildingNext;
    default: return Command::None; // diagonals and opposite directions do nothing
    }
}
} // namespace

State Poll(std::uint64_t now)
{
    const Reader read = g_reader ? g_reader : &Read;
    State out;
    if (g_slot >= 0) {
        if (read(static_cast<unsigned>(g_slot), &out)) {
            out.connected = true;
            Rumble(now);
            return out;
        }
        StopRumble();
        g_slot = -1;
        g_scanAt = now + 1000;
        return {}; // publish a disconnect before another slot can take over
    }
    if (now < g_scanAt) {
        return {};
    }
    g_scanAt = now + 1000;
    for (unsigned slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
        out = {};
        if (read(slot, &out)) {
            g_slot = static_cast<int>(slot);
            g_motor = -1;
            g_rumbleAt = now;
            g_rumbling = true;
            Rumble(now);
            out.connected = true;
            return out;
        }
    }
    return {};
}

void Shutdown()
{
    SetWindow(nullptr, nullptr);
    StopRumble();
    if (g_module) FreeLibrary(g_module);
    g_module = nullptr;
    g_getState = nullptr;
    g_setState = nullptr;
    g_tried = false;
    g_slot = -1;
    g_scanAt = 0;
}

void SetReaderForTest(Reader reader, Rumbler rumbler)
{
    Shutdown();
    g_reader = reader;
    g_rumbler = rumbler;
}

void LostFocus() { ++g_focus; ResetControls(); }

Resolved Resolve(std::span<const Binding> bindings, unsigned buttons, bool rt, bool lt)
{
    const auto matches = [=](const Binding &b) { return b.buttons != 0 && (buttons & b.buttons) == b.buttons && (!b.rt || rt) && (!b.lt || lt); };
    const auto size = [](const Binding &b) { return std::popcount(b.buttons) + (b.rt ? 1 : 0) + (b.lt ? 1 : 0); };
    Resolved out;
    for (const auto &binding : bindings) {
        if (binding.buttons && (buttons & binding.buttons) == binding.buttons) out.held |= Action(binding.command);
        if (!matches(binding)) continue;
        bool shadowed = false;
        for (const auto &other : bindings) {
            if ((other.buttons & binding.buttons) && matches(other) && size(other) > size(binding)) {
                shadowed = true;
                break;
            }
        }
        if (shadowed) { out.suppressed |= Action(binding.command); continue; }
        out.actions |= Action(binding.command);
        if (binding.command != Command::LeftMouse && binding.command != Command::RightMouse) out.consumed |= binding.buttons;
    }
    out.suppressed &= ~out.actions; // a more specific binding may intentionally invoke the same action
    return out;
}

Resolved ResolveDefault(unsigned buttons, bool rt, bool lt)
{
    static constexpr Binding bindings[] = {
        {A, false, Command::LeftMouse}, {B, false, Command::RightMouse},
        {Up, true, Command::CategoryPrevious}, {Down, true, Command::CategoryNext},
        {Left, true, Command::BuildingPrevious}, {Right, true, Command::BuildingNext},
        {X, true, Command::Road}, {Y, true, Command::Roadblock}, {B, true, Command::Clear},
        {LB, false, Command::Pause}, {LB, false, Command::Slower, true},
        {RB, false, Command::Faster, true}, {X, false, Command::Pick},
        {RB, false, Command::Messages},
        {A, true, Command::Pick},
        {A, false, Command::MinistryReligion, true},
        {Y, false, Command::MinistryWorkforce, true}, {X, false, Command::MinistryCommerce, true},
        {Y, false, Command::Rotate},
        {Menu, false, Command::Escape}, {View, false, Command::CitySummary},
        {Menu, false, Command::MissionGoals, true},
        {View, false, Command::ChinaMap, true},
        {LeftStick, false, Command::ToggleOverlay},
        {RightStick, false, Command::MapNorth, true},
        {Up, false, Command::NavUp}, {Down, false, Command::NavDown},
        {Left, false, Command::NavLeft}, {Right, false, Command::NavRight},
        {Up, false, Command::InformationPrevious, true}, {Down, false, Command::InformationNext, true},
        {Left, false, Command::OverlayPrevious, true}, {Right, false, Command::OverlayNext, true},
        // Both triggers retain RT construction actions.
        {Up, true, Command::CategoryPrevious, true}, {Down, true, Command::CategoryNext, true},
        {Left, true, Command::BuildingPrevious, true}, {Right, true, Command::BuildingNext, true},
        {A, true, Command::Pick, true}, {X, true, Command::Road, true}, {Y, true, Command::Roadblock, true},
    };
    return Resolve(bindings, buttons, rt, lt);
}

void Controls::Reset()
{
    armed_ = trigger_ = leftTrigger_ = rightBlocked_ = false;
    arrows_ = 0;
    blocked_ = previousActions_ = speed_ = navigation_ = 0;
    last_ = wheelAt_ = speedAt_ = navigationAt_ = 0;
    wheel_ = turn_ = 0;
    helpAt_ = 0;
}

Frame Controls::Update(const State &s, bool allowed, bool scrollAllowed, std::uint64_t now, bool dialog)
{
    if (focus_ != g_focus) { Reset(); focus_ = g_focus; }
    if (!allowed || !s.connected) { Reset(); return {}; }
    const double seconds = last_ && now >= last_ ? std::min<std::uint64_t>(now - last_, 50) / 1000.0 : 0.0;
    last_ = now;
    if (!armed_) {
        armed_ = s.rightTrigger < 90 && s.leftTrigger < 90 && (s.buttons & (A | B | X | Y | Menu | View | LeftStick | RightStick | LB | RB | Up | Down | Left | Right)) == 0 &&
                 std::hypot(static_cast<double>(s.leftX), static_cast<double>(s.leftY)) <= 7849 &&
                 std::abs(static_cast<int>(s.rightX)) < 9000 && std::abs(static_cast<int>(s.rightY)) < 9000;
        return {};
    }
    trigger_ = s.rightTrigger >= (trigger_ ? 90 : 140);
    leftTrigger_ = s.leftTrigger >= (leftTrigger_ ? 90 : 140);
    const auto resolved = ResolveDefault(s.buttons, trigger_, leftTrigger_);
    blocked_ &= resolved.held;
    blocked_ |= resolved.suppressed;
    const ActionMask active = resolved.actions & ~blocked_;
    Frame out;
    if (trigger_ && leftTrigger_) out.mouse |= MiddleMouse;
    if (active & Action(Command::LeftMouse)) out.mouse |= LeftMouse;
    if (active & Action(Command::RightMouse)) out.mouse |= RightMouse;
    constexpr ActionMask navMask = Action(Command::NavUp) | Action(Command::NavDown) | Action(Command::NavLeft) | Action(Command::NavRight) |
                                 Action(Command::InformationPrevious) | Action(Command::InformationNext) |
                                 Action(Command::OverlayPrevious) | Action(Command::OverlayNext);
    constexpr ActionMask events = Action(Command::Pause) | Action(Command::Slower) | Action(Command::Faster) | Action(Command::Pick) | Action(Command::Rotate) | navMask |
                                Action(Command::MapNorth) | Action(Command::CitySummary) | Action(Command::ChinaMap) | Action(Command::ToggleOverlay) |
                                Action(Command::MissionGoals) | Action(Command::Messages) |
                                Action(Command::MinistryReligion) | Action(Command::MinistryWorkforce) | Action(Command::MinistryCommerce);
    out.events = active & ~previousActions_ & events;
    // Defer Escape until release so a long press never dismisses a native dialog.
    const ActionMask menu = Action(Command::Escape);
    if (resolved.suppressed & menu) helpAt_ = 0;
    if ((active & menu) && !(previousActions_ & menu)) helpAt_ = now + 1000;
    if (helpAt_ && (now >= helpAt_ || !(active & menu))) {
        out.events |= Action(now >= helpAt_ ? Command::GamepadHelp : Command::Escape);
        helpAt_ = 0;
    }
    previousActions_ = active;
    const ActionMask speed = active & (Action(Command::Slower) | Action(Command::Faster));
    if (!std::has_single_bit(speed)) {
        speed_ = 0;
        out.events &= ~(Action(Command::Slower) | Action(Command::Faster));
    }
    else if (speed_ != speed) { speed_ = speed; out.events |= speed; speedAt_ = now + 350; }
    else if (now >= speedAt_) { out.events |= speed; speedAt_ = now + 180; }
    const ActionMask navigation = active & navMask;
    if (!std::has_single_bit(navigation)) { navigation_ = 0; out.events &= ~navMask; }
    else if (navigation_ != navigation) { navigation_ = navigation; out.events |= navigation; navigationAt_ = now + 350; }
    else if (now >= navigationAt_) { out.events |= navigation; navigationAt_ = now + 180; }
    const double x = std::clamp(s.leftX / 32767.0, -1.0, 1.0), y = std::clamp(s.leftY / 32767.0, -1.0, 1.0);
    const double length = std::hypot(x, y), dead = 7849.0 / 32767;
    if (length > dead) {
        const double magnitude = (std::min(length, 1.0) - dead) / (1.0 - dead);
        const double distance = magnitude * magnitude * 1100.0 * seconds * (leftTrigger_ ? 3.0 : 1.0);
        out.dx = x / length * distance;
        out.dy = -y / length * distance; // XInput Y points up
    }
    const auto axis = [&](int value, unsigned positive, unsigned negative) {
        const int pos = (arrows_ & positive) ? 9000 : 12000;
        const int neg = (arrows_ & negative) ? 9000 : 12000;
        if (value >= pos) out.arrows |= positive;
        if (value <= -neg) out.arrows |= negative;
    };
    const bool centered = std::abs(static_cast<int>(s.rightX)) < 9000 && std::abs(static_cast<int>(s.rightY)) < 9000;
    if (centered) { rightBlocked_ = false; turn_ = 0; }
    if (leftTrigger_ || dialog) {
        if (!centered) rightBlocked_ = true;
        // Lock the dominant axis for each tilt. A diagonal must not rotate and zoom together.
        if (scrollAllowed && leftTrigger_ && !wheel_ && !turn_ &&
            std::abs(int(s.rightX)) >= 12000 && std::abs(int(s.rightX)) > std::abs(int(s.rightY))) {
            turn_ = s.rightX < 0 ? -1 : 1;
            if (!(s.buttons & RightStick)) out.events |= Action(turn_ < 0 ? Command::MapLeft : Command::MapRight);
        }
        const int threshold = wheel_ ? 9000 : 12000;
        const int direction = s.rightY >= threshold ? 1 : s.rightY <= -threshold ? -1 : 0;
        if ((!scrollAllowed && !dialog) || (!dialog && turn_) || !direction) wheel_ = 0;
        else if (direction != wheel_) { wheel_ = direction; out.wheel = direction; wheelAt_ = now + 350; }
        else if (now >= wheelAt_) { out.wheel = direction; wheelAt_ = now + 180; }
    }
    else {
        wheel_ = 0;
        if (scrollAllowed && !rightBlocked_) { axis(s.rightX, Right, Left); axis(s.rightY, Up, Down); }
    }
    arrows_ = out.arrows;
    return out;
}

void Chords::Reset()
{
    armed_ = trigger_ = false;
    previous_ = direction_ = 0;
    repeatAt_ = 0;
}

Command Chords::Update(const State &s, bool allowed, std::uint64_t now)
{
    constexpr unsigned relevant = Up | Down | Left | Right | X | Y | B;
    if (focus_ != g_focus) {
        Reset();
        focus_ = g_focus;
    }
    if (!s.connected || !allowed) {
        Reset();
        return Command::None;
    }
    const unsigned buttons = s.buttons & relevant;
    if (!armed_) {
        armed_ = s.rightTrigger < 90 && buttons == 0;
        previous_ = buttons;
        return Command::None;
    }
    trigger_ = s.rightTrigger >= (trigger_ ? 90 : 140);
    const unsigned pressed = buttons & ~previous_;
    previous_ = buttons;
    if (!trigger_) {
        direction_ = 0;
        return Command::None;
    }
    const auto resolved = ResolveDefault(buttons, trigger_);
    const unsigned face = buttons & (X | Y | B);
    if (face != 0) {
        direction_ = 0;
        const ActionMask actions = resolved.actions & (Action(Command::Road) | Action(Command::Roadblock) | Action(Command::Clear));
        if (std::has_single_bit(actions) && (pressed & face)) {
            return static_cast<Command>(std::countr_zero(actions));
        }
        return Command::None;
    }
    const unsigned d = buttons & (Up | Down | Left | Right);
    const Command candidate = Direction(d);
    const Command command = (resolved.actions & Action(candidate)) ? candidate : Command::None;
    if (command == Command::None) {
        direction_ = 0;
        return Command::None;
    }
    if (direction_ != d) {
        direction_ = d;
        repeatAt_ = now + 350;
        return command;
    }
    if (now >= repeatAt_) {
        repeatAt_ = now + 120; // never catch up a backlog after a stall
        return command;
    }
    return Command::None;
}
namespace {
void MouseButtons(unsigned wanted)
{
    for (unsigned button : {LeftMouse, RightMouse, MiddleMouse}) {
        if ((g_mouse & button) == (wanted & button)) continue;
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwExtraInfo = kMouseInputTag;
        const bool down = (wanted & button) != 0;
        input.mi.dwFlags = button == LeftMouse ? (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP)
                         : button == RightMouse ? (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP)
                         : (down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP);
        const bool sent = g_output ? g_output->mouse(button, (wanted & button) != 0) : SendInput(1, &input, sizeof(input)) == 1;
        if (sent) g_mouse ^= button;
    }
}
void Arrows(unsigned wanted, std::uint64_t now = 0)
{
    const unsigned before = g_arrows;
    g_arrows = wanted; // the game's key polls during a key message already see the new state
    const unsigned buttons[] = {Left, Up, Right, Down};
    const unsigned vks[] = {VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN};
    for (int i = 0; i < 4; ++i) {
        const bool changed = ((before ^ wanted) & buttons[i]) != 0;
        const bool down = (wanted & buttons[i]) != 0;
        if (changed) {
            if (g_keys) g_keys(vks[i], down);
            g_arrowRepeat[i] = down ? now + 40 : 0;
        }
        else if (down && now >= g_arrowRepeat[i]) {
            // Classic scrolling consumes a WM_KEYDOWN flag on every step. Smooth scrolling also sees Held().
            if (g_keys) g_keys(vks[i], true);
            g_arrowRepeat[i] = now + 40; // no backlog after a stall
        }
    }
}
void MoveMouse(const Frame &frame)
{
    if (frame.dx == 0 && frame.dy == 0) return;
    if (g_output) { g_output->move(g_window, frame.dx, frame.dy); return; }
    RECT client{};
    POINT origin{}, point{};
    if (!GetClientRect(g_window, &client) || !ClientToScreen(g_window, &origin) || !GetCursorPos(&point) ||
        client.right <= 0 || client.bottom <= 0) return;
    const double scale = client.bottom / 1080.0;
    g_carryX += frame.dx * scale;
    g_carryY += frame.dy * scale;
    const int dx = static_cast<int>(g_carryX), dy = static_cast<int>(g_carryY);
    g_carryX -= dx;
    g_carryY -= dy;
    if (!dx && !dy) return;
    const int x = std::clamp(static_cast<int>(point.x) + dx, static_cast<int>(origin.x), static_cast<int>(origin.x + client.right - 1));
    const int y = std::clamp(static_cast<int>(point.y) + dy, static_cast<int>(origin.y), static_cast<int>(origin.y + client.bottom - 1));
    SetCursorPos(x, y); // real client pixels; the virtual-display layer maps them for the game
}
void CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) { Update(); }
} // namespace

void ResetControls()
{
    g_leftClickToken = 0;
    g_controls.Reset();
    g_state = {};
    g_carryX = g_carryY = 0;
    g_primaryHeld = g_primaryRight = false;
    g_secondaryHeld = g_secondaryConsumed = false;
    MouseButtons(0);
    Arrows(0);
    StopRumble();
}
void Configure(const Context *context)
{
    ResetControls();
    g_context = context;
}
void SetWindow(void *window, KeySink keys)
{
    ResetControls();
    if (g_timer) KillTimer(g_window, g_timer);
    g_timer = 0;
    g_window = static_cast<HWND>(window);
    g_keys = keys;
    if (g_window && !g_output) g_timer = SetTimer(g_window, reinterpret_cast<UINT_PTR>(&Timer), 8, &Timer);
}
void SetOutputForTest(const OutputSystem *system)
{
    SetWindow(nullptr, nullptr); // release through the old output, not the new one
    g_output = system;
}
void Update()
{
    if (g_updating) return;
    g_updating = true;
    const bool foreground = g_window && (g_output ? g_output->active(g_window)
                              : IsWindow(g_window) && !IsIconic(g_window) && GetForegroundWindow() == g_window);
    const bool allowed = foreground && g_context && g_context->enabled && g_context->enabled();
    if (!allowed) ResetControls();
    else {
        const auto now = g_output ? g_output->now() : GetTickCount64();
        g_state = Poll(now);
        const bool city = g_context->scrollAllowed && g_context->scrollAllowed();
        const bool dialog = !city && g_context->dialogOpen && g_context->dialogOpen();
        const Frame frame = g_controls.Update(g_state, true, city, now, dialog);
        MoveMouse(frame);
        const bool primary = (frame.mouse & LeftMouse) != 0;
        if (primary && !g_primaryHeld) g_primaryRight = g_context->primaryIsRight && g_context->primaryIsRight();
        g_primaryHeld = primary;
        unsigned mouse = frame.mouse;
        const bool secondary = (mouse & RightMouse) != 0;
        if (secondary && !g_secondaryHeld) g_secondaryConsumed = g_context->secondaryAction && g_context->secondaryAction();
        g_secondaryHeld = secondary;
        if (secondary && g_secondaryConsumed) mouse &= ~RightMouse;
        if (primary && g_primaryRight) mouse = (mouse & ~LeftMouse) | RightMouse;
        MouseButtons(mouse);
        Arrows(frame.arrows, now);
        if (frame.wheel && (dialog || (city && g_context->zoomAllowed && g_context->zoomAllowed()))) {
            if (g_output) { if (g_output->wheel) g_output->wheel(frame.wheel); }
            else {
                INPUT input{};
                input.type = INPUT_MOUSE;
                input.mi.dwFlags = MOUSEEVENTF_WHEEL;
                input.mi.mouseData = static_cast<DWORD>(frame.wheel * WHEEL_DELTA);
                SendInput(1, &input, sizeof(input));
            }
        }
        if (g_context->command) {
            ActionMask events = frame.events;
            while (events) {
                const int action = std::countr_zero(events);
                events &= events - 1;
                g_context->command(static_cast<Command>(action));
            }
        }
    }
    g_updating = false;
}
State CurrentState() { return g_state; }
void ObserveLeftButton(bool down, std::uintptr_t extraInfo)
{
    if (extraInfo != kMouseInputTag) g_leftClickToken = 0;
    else if (down) g_leftClickToken = ++g_leftClickSerial;
}
std::uint64_t LeftClickToken() { return g_leftClickToken; }
bool Held(unsigned vk)
{
    switch (vk) {
    case VK_LEFT: return (g_arrows & Left) != 0;
    case VK_RIGHT: return (g_arrows & Right) != 0;
    case VK_UP: return (g_arrows & Up) != 0;
    case VK_DOWN: return (g_arrows & Down) != 0;
    default: return false;
    }
}
} // namespace core::input::gamepad
