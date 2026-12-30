#include "core/input/gamepad.h"
#include "core/input/navigation.h"
#include "games/emperor/build_catalog.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>

namespace gp = core::input::gamepad;
namespace bc = emperor::build_catalog;
namespace {
int checks = 0;
void Check(bool ok, const char *why)
{
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}
unsigned connected = 0, reads = 0;
struct Pulse { unsigned slot, left, right; };
std::vector<Pulse> pulses;
void Rumble(unsigned slot, unsigned short left, unsigned short right) { pulses.push_back({slot, left, right}); }
gp::State runtime;
std::uint64_t clockNow = 100;
bool front = true, inputOn = true, scrollOn = true;
bool zoomOn = true;
bool secondaryConsume = false;
unsigned secondaryQueries = 0;
bool SecondaryAction() { ++secondaryQueries; return secondaryConsume; }
int wheelNotches = 0;
std::vector<gp::Command> commands;
void Wheel(int notches) { wheelNotches += notches; }
void Command(gp::Command command) { commands.push_back(command); }
bool ZoomOn() { return zoomOn; }
bool DialogOpen() { return !scrollOn; }
struct Edge { unsigned button; bool down; };
std::vector<Edge> mouseEdges, keyEdges;
double movedX = 0, movedY = 0;
bool RuntimeRead(unsigned slot, gp::State *out) { *out = runtime; return slot == 0 && runtime.connected; }
std::uint64_t Clock() { return clockNow; }
bool Active(void *window) { return front && window == reinterpret_cast<void *>(1); }
void Move(void *, double x, double y) { movedX += x; movedY += y; }
bool Mouse(unsigned button, bool down) { mouseEdges.push_back({button, down}); return true; }
void Key(unsigned vk, bool down) { keyEdges.push_back({vk, down}); }
bool InputOn() { return inputOn; }
bool ScrollOn() { return scrollOn; }
bool Read(unsigned slot, gp::State *out)
{
    ++reads;
    *out = {true, gp::X, 200};
    return (connected & (1u << slot)) != 0;
}
int tools[48][33]{};
bool enabled[48][33]{};
int Tool(int menu, int slot) { return tools[menu][slot]; }
bool Available(int menu, int slot) { return enabled[menu][slot]; }
int Child(int, int tool) { return tool >= 1000 ? tool - 1000 : -1; }
void Add(int menu, int slot, int tool, bool on = true) { tools[menu][slot] = tool; enabled[menu][slot] = on; }
} // namespace

int main()
{
    using C = gp::Command;
    Check(gp::LeftClickToken() == 0, "mouse source starts without a gamepad click");
    gp::ObserveLeftButton(true, gp::kMouseInputTag);
    const auto firstClick = gp::LeftClickToken();
    Check(firstClick != 0, "tagged left press identifies a gamepad click");
    gp::ObserveLeftButton(false, gp::kMouseInputTag);
    Check(gp::LeftClickToken() == firstClick, "tagged release preserves the same click token");
    gp::ObserveLeftButton(true, 0);
    Check(gp::LeftClickToken() == 0, "physical mouse press clears the gamepad click source");
    gp::ObserveLeftButton(false, gp::kMouseInputTag);
    Check(gp::LeftClickToken() == 0, "tagged release cannot turn a physical press into a gamepad click");
    gp::ObserveLeftButton(true, gp::kMouseInputTag);
    Check(gp::LeftClickToken() > firstClick, "next gamepad click gets a distinct token");
    gp::ObserveLeftButton(false, 0);
    Check(gp::LeftClickToken() == 0, "physical mouse release clears the gamepad click source");
    gp::ObserveLeftButton(true, gp::kMouseInputTag);
    gp::LostFocus();
    Check(gp::LeftClickToken() == 0, "focus loss clears the gamepad click source");
    gp::Chords keys;
    gp::State s{true, 0, 0};
    std::uint64_t t = 0;
    auto update = [&] { return keys.Update(s, true, t); };
    Check(update() == C::None, "neutral arms without action");
    s = {true, gp::Right, 139};
    Check(update() == C::None, "RT below on threshold");
    s.rightTrigger = 140;
    Check(update() == C::BuildingNext, "RT+Right first step");
    Check(update() == C::None, "no frame-based repeat");
    t = 349;
    Check(update() == C::None, "wait for repeat");
    t = 350;
    Check(update() == C::BuildingNext, "first repeat at 350ms");
    t = 469;
    Check(update() == C::None, "repeat interval");
    t = 470;
    Check(update() == C::BuildingNext, "next repeat at 120ms");
    t = 100000;
    Check(update() == C::BuildingNext && update() == C::None, "no backlog after a stall");
    s.rightTrigger = 100;
    Check(update() == C::None && keys.Held(), "RT hysteresis");
    s.rightTrigger = 89;
    Check(update() == C::None && !keys.Held(), "RT released below threshold");
    s = {true, gp::Left, 200};
    Check(update() == C::BuildingPrevious, "opposite direction immediately");
    s.buttons = gp::Up;
    Check(update() == C::CategoryPrevious, "category previous");
    s.buttons = gp::Down;
    Check(update() == C::CategoryNext, "category next");
    s.buttons = gp::Up | gp::Down;
    Check(update() == C::None, "opposite directions cancel");
    s.buttons = gp::Up | gp::Right;
    Check(update() == C::None, "diagonal is not two actions");
    for (auto button : {gp::X, gp::Y, gp::B}) {
        s.buttons = 0; update();
        s.buttons = button;
        const auto expected = button == gp::X ? C::Road : button == gp::Y ? C::Roadblock : C::Clear;
        Check(update() == expected, "face chord fires");
        t += 1000;
        Check(update() == C::None, "face chord never repeats");
    }
    s.buttons = gp::X | gp::B;
    Check(update() == C::None, "ambiguous face buttons do nothing");
    keys.Reset(); s = {true, gp::B, 200};
    Check(update() == C::None, "neutral required on attach");
    s = {true, 0, 0}; update();
    s.buttons = gp::B; update(); s.rightTrigger = 200;
    Check(update() == C::None, "holding B before RT does not select clear");
    gp::LostFocus();
    Check(update() == C::None && !keys.Held(), "focus change disarms held chord");
    s = {true, 0, 0}; update(); s = {true, gp::X, 200};
    Check(update() == C::Road, "neutral rearms after focus change");
    Check(keys.Update(s, false, t) == C::None, "modal context blocks input");
    Check(update() == C::None, "closing modal does not fire held controls");
    s = {false, 0, 0}; update(); s = {true, gp::Right, 200};
    Check(update() == C::None, "reconnect requires neutral");
    gp::SetReaderForTest(&Read);
    Check(!gp::Poll(0).connected && reads == 4, "scan all slots when absent");
    gp::Poll(999);
    Check(reads == 4, "disconnected scanning is throttled");
    connected = 4;
    Check(gp::Poll(1000).connected && reads == 7, "find slot two");
    connected = 5;
    const unsigned before = reads;
    Check(gp::Poll(1001).connected && reads == before + 1, "keep selected controller despite lower new slot");
    connected = 1;
    Check(!gp::Poll(1002).connected, "report disconnect before changing controller");
    Check(!gp::Poll(1500).connected, "wait before takeover");
    Check(gp::Poll(2002).connected, "recover on another controller");
    gp::SetReaderForTest(nullptr);

    // Both triggers/buttons are resolved centrally; a shorter match must never fire underneath a longer one.
    const gp::Binding bindings[] = {{gp::A, false, C::LeftMouse}, {gp::B, false, C::RightMouse},
        {gp::B, true, C::Clear}, {gp::A | gp::B, true, C::Road}, {gp::A | gp::B | gp::X, true, C::Roadblock}};
    auto resolved = gp::Resolve(bindings, gp::B, false);
    Check(resolved.actions == gp::Action(C::RightMouse), "B alone resolves to right mouse");
    resolved = gp::Resolve(bindings, gp::B, true);
    Check(resolved.actions == gp::Action(C::Clear), "RT+B suppresses B");
    resolved = gp::Resolve(bindings, gp::A | gp::B, true);
    Check(resolved.actions == gp::Action(C::Road), "three-part chord suppresses two-part and one-part matches");
    resolved = gp::Resolve(bindings, gp::A | gp::B | gp::X, true);
    Check(resolved.actions == gp::Action(C::Roadblock), "longest four-part chord wins regardless of declaration order");
    Check(gp::ResolveDefault(gp::A | gp::B, true).actions == (gp::Action(C::Pick) | gp::Action(C::Clear)),
          "independent RT+A and RT+B chords coexist without mouse clicks");
    gp::Controls controls;
    s = {true, 0, 0}; t = 100;
    auto move = [&](bool allowed = true, bool scroll = true) { return controls.Update(s, allowed, scroll, t); };
    Check(move().mouse == 0, "mouse arms at neutral");
    s.buttons = gp::A; t += 16;
    Check(move().mouse == gp::LeftMouse, "A holds left mouse for dragging");
    t += 16;
    Check(move().mouse == gp::LeftMouse, "held A stays down, not repeated clicks");
    s.buttons = 0;
    Check(move().mouse == 0, "release A releases left mouse");
    s.buttons = gp::B;
    Check(move().mouse == gp::RightMouse, "B holds right mouse");
    s.rightTrigger = 200;
    Check(move().mouse == 0, "longer RT+B takes over and releases the short action");
    s.rightTrigger = 0;
    Check(move().mouse == 0, "releasing RT first cannot fall through to a B click");
    s.buttons = 0; move(); s.buttons = gp::B;
    Check(move().mouse == gp::RightMouse, "B rearms only after it has been released");
    s.buttons = 0; move(); s.buttons = gp::B; s.rightTrigger = 200;
    Check(move().mouse == 0, "RT+B never starts a right click");
    s.buttons = gp::A;
    auto pickFrame = move();
    Check(pickFrame.mouse == 0 && pickFrame.events == gp::Action(C::Pick), "RT+A picks without clicking A");
    Check(move().events == 0, "held RT+A picks only once");
    s.rightTrigger = 0;
    Check(move().mouse == 0 && move().events == 0, "releasing RT before A never falls through to a click");
    s.buttons = 0; move(); s.buttons = gp::A;
    Check(move().mouse == gp::LeftMouse, "fresh A after release restores normal clicking");
    struct MinistryShortcut { unsigned button; C ministry, plain, construction; };
    for (const auto &shortcut : {MinistryShortcut{gp::A, C::MinistryReligion, C::LeftMouse, C::Pick},
                                 MinistryShortcut{gp::X, C::MinistryCommerce, C::Pick, C::Road},
                                 MinistryShortcut{gp::Y, C::MinistryWorkforce, C::Rotate, C::Roadblock}}) {
        s = {true, 0, 0}; move();
        s.leftTrigger = 200; s.buttons = shortcut.button;
        const auto ministry = move();
        Check(ministry.mouse == 0 && ministry.events == gp::Action(shortcut.ministry),
              "LT face shortcut invokes only its ministry, without a click or plain action");
        t += 1000;
        Check(move().events == 0 && move().mouse == 0, "holding a ministry shortcut does not repeat");
        s.leftTrigger = 0;
        Check(move().events == 0 && move().mouse == 0, "releasing LT before face button cannot click, pick or rotate");
        s.buttons = 0; move(); s.buttons = shortcut.button;
        const auto plain = move();
        Check(shortcut.plain == C::LeftMouse ? plain.mouse == gp::LeftMouse : plain.events == gp::Action(shortcut.plain),
              "plain face action rearms after the ministry shortcut is released");
        Check(gp::ResolveDefault(shortcut.button, true, true).actions == gp::Action(shortcut.construction),
              "both triggers keep the construction shortcut and suppress the ministry");
    }
    s = {true, 0, 0}; move();
    s.buttons = 0; s.rightTrigger = 0; s.leftX = 3000; t += 16;
    auto frame = move();
    Check(frame.dx == 0 && frame.dy == 0, "left-stick dead zone prevents drift");
    s.leftX = 32767; t += 16; frame = move();
    Check(std::abs(frame.dx - 17.6) < 0.0001 && frame.dy == 0, "full stick has time-based horizontal speed");
    s.leftY = 32767; t += 16; frame = move();
    Check(frame.dx > 0 && frame.dy < 0 && std::abs(std::hypot(frame.dx, frame.dy) - 17.6) < 0.0001,
          "diagonal motion is normalized and XInput up maps to screen up");
    s.leftTrigger = 140; t += 16;
    const auto fast = move();
    Check(std::abs(fast.dx - 3 * frame.dx) < 0.0001 && std::abs(fast.dy - 3 * frame.dy) < 0.0001,
          "LT triples both axes of left-stick motion");
    s.leftTrigger = 0; s.rightTrigger = 200; t += 16;
    const auto normal = move();
    Check(std::abs(normal.dx - frame.dx) < 0.0001 && std::abs(normal.dy - frame.dy) < 0.0001,
          "RT alone keeps normal pointer speed");
    s.rightTrigger = 0;
    s.leftX = 10000; s.leftY = 0; t += 16; frame = move();
    Check(frame.dx > 0 && frame.dx < 1, "response curve allows precise slow movement");
    s.leftX = 32767; t += 5000;
    Check(move().dx <= 55.01, "stalled frames cannot teleport the cursor");
    s.leftX = 0; s.rightX = 13000; t += 16;
    Check(move().arrows == gp::Right, "right stick engages right arrow");
    s.rightX = 10000;
    Check(move().arrows == gp::Right, "arrow hysteresis keeps a near-threshold direction steady");
    s.rightX = 8999;
    Check(move().arrows == 0, "arrow releases below off threshold");
    s.rightX = -20000; s.rightY = 20000;
    Check(move().arrows == (gp::Left | gp::Up), "right-stick diagonal holds two arrows");
    s.buttons = gp::A;
    frame = move(true, false);
    Check(frame.arrows == 0 && frame.mouse == gp::LeftMouse, "dialogs disable scrolling but retain mouse control");
    frame = move(false);
    Check(frame.mouse == 0 && frame.arrows == 0, "disabled context releases all held states");
    Check(move().mouse == 0, "returning with A held cannot cause a stray click");
    s = {true, 0, 0}; move(); s.buttons = gp::A;
    Check(move().mouse == gp::LeftMouse, "neutral rearms mouse after context change");
    gp::LostFocus();
    Check(move().mouse == 0, "focus epoch disarms mouse even between polling passes");
    s = {true, 0, 0}; move(); s = {false, 0, 0};
    frame = move();
    Check(frame.mouse == 0 && frame.arrows == 0, "disconnect releases mouse and arrows");
    s = {true, gp::A, 0};
    Check(move().mouse == 0, "reconnection cannot press a held A before neutral");
    gp::Controls once, twice;
    s = {true, 0, 0}; once.Update(s, true, true, 100); twice.Update(s, true, true, 100);
    s.leftX = 32767;
    const auto whole = once.Update(s, true, true, 132);
    const auto half1 = twice.Update(s, true, true, 116), half2 = twice.Update(s, true, true, 132);
    Check(std::abs(whole.dx - half1.dx - half2.dx) < 0.0001, "pointer speed does not depend on frame rate");

    connected = 1;
    gp::SetReaderForTest(&Read, &Rumble); pulses.clear();
    gp::Poll(0); gp::Poll(199);
    Check(pulses.size() == 1 && pulses[0].left == 32767 && pulses[0].right == 32767, "first connection pulse starts once");
    gp::Poll(200); gp::Poll(349);
    Check(pulses.size() == 2 && pulses.back().left == 0, "first pulse ends at 200ms");
    gp::Poll(350); gp::Poll(549);
    Check(pulses.size() == 3 && pulses.back().left == 32767, "second pulse after 150ms gap");
    gp::Poll(550); gp::Poll(2000);
    Check(pulses.size() == 4 && pulses.back().left == 0, "second pulse ends after another 200ms, no repeats");
    gp::SetReaderForTest(&Read, &Rumble); pulses.clear(); gp::Poll(0); gp::LostFocus();
    Check(pulses.size() == 2 && pulses.back().left == 0, "focus loss stops vibration immediately");
    gp::SetReaderForTest(&Read, &Rumble); pulses.clear(); gp::Poll(0); connected = 0; gp::Poll(100);
    Check(pulses.size() == 2 && pulses.back().left == 0, "disconnect stops vibration");
    connected = 1; gp::Poll(1100);
    Check(pulses.size() == 3 && pulses.back().left == 32767, "reconnected controller gets a new notification");
    gp::Shutdown();
    Check(pulses.back().left == 0, "shutdown stops motors");
    gp::SetReaderForTest(&Read, &Rumble); pulses.clear(); gp::Poll(0); gp::Poll(1000);
    Check(pulses.size() == 2 && pulses.back().left == 0, "late passes never replay missed vibration pulses");
    gp::SetReaderForTest(nullptr);

    // New chords and plain actions, including release-order fall-through and timed repeats.
    gp::Controls extra;
    std::uint64_t time = 100;
    s = {true, 0, 0};
    auto action = [&] { return extra.Update(s, true, true, time); };
    action();
    s.buttons = gp::Menu;
    Check(action().events == 0, "Menu waits for release or hold");
    time += 999; Check(action().events == 0, "no early help or Escape");
    ++time; Check(action().events == gp::Action(C::GamepadHelp), "Menu opens help at one second");
    time += 4000; Check(action().events == 0, "held Menu does not repeat help");
    s.buttons = 0; Check(action().events == 0, "release after help does not close it");
    s.leftTrigger = 200; s.buttons = gp::Menu;
    Check(action().events == gp::Action(C::MissionGoals), "LT+Menu opens mission goals without Escape");
    time += 2500; Check(action().events == 0, "held LT+Menu never opens help or repeats goals");
    s.leftTrigger = 0;
    Check(action().events == 0, "LT release before Menu cannot start Escape or help");
    s.buttons = 0; Check(action().events == 0, "Menu release after goals cannot escape");
    s.buttons = gp::Menu; Check(action().events == 0, "plain Menu still waits for release");
    s.leftTrigger = 200;
    Check(action().events == gp::Action(C::MissionGoals), "adding LT to held Menu cancels pending Escape");
    s.buttons = 0; Check(action().events == 0, "Menu release before LT cannot escape");
    s.leftTrigger = 0; action(); s.buttons = gp::RB;
    Check(action().events == gp::Action(C::Messages), "RB opens Messages");
    time += 2500; Check(action().events == 0, "held RB does not repeat Messages");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::RB;
    Check(action().events == gp::Action(C::Faster), "LT+RB speeds up without opening Messages");
    s.leftTrigger = 0;
    Check(action().events == 0, "LT release before RB cannot open Messages");
    s.buttons = 0; action(); s.buttons = gp::RB;
    Check(action().events == gp::Action(C::Messages), "fresh RB rearms Messages after speed chord");
    s.buttons = 0; action(); s.buttons = gp::Menu; action();
    ++time; s.buttons = 0;
    Check(action().events == gp::Action(C::Escape), "plain Menu still escapes after new chords");
    s.buttons = 0; action(); s.buttons = gp::View;
    Check(action().events == gp::Action(C::CitySummary), "View opens City Summary");
    time += 1000; Check(action().events == 0, "held View does not toggle the summary");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::View;
    Check(action().events == gp::Action(C::ChinaMap), "LT+View opens only the China map");
    time += 1000; Check(action().events == 0, "held LT+View does not repeat");
    s.leftTrigger = 0;
    Check(action().events == 0, "releasing LT before View cannot open City Summary");
    s.buttons = 0; action(); s.buttons = gp::View;
    Check(action().events == gp::Action(C::CitySummary), "fresh View rearms after the map chord");
    extra.Reset();
    s.buttons = gp::Menu;
    Check(action().events == 0 && action().events == 0, "Menu held at reconnection requires neutral");
    s.buttons = 0; action(); s.buttons = gp::Menu;
    action(); s.buttons = 0;
    Check(action().events == gp::Action(C::Escape), "Menu rearms after neutral and sends Esc on short release");
    extra.Reset(); s.buttons = gp::View;
    Check(action().events == 0 && action().events == 0, "View held at reconnection requires neutral");
    s.buttons = 0; action();
    s.buttons = gp::LeftStick;
    Check(action().events == gp::Action(C::ToggleOverlay), "left stick click toggles the current overlay");
    time += 1000; Check(action().events == 0, "holding stick click cannot repeatedly toggle overlays");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::Right;
    Check(action().events == gp::Action(C::OverlayNext), "LT+Right cycles overlays instead of moving cursor");
    time += 349; Check(action().events == 0, "overlay cycle repeat delay");
    ++time; Check(action().events == gp::Action(C::OverlayNext), "overlay cycle repeats at 350ms");
    time += 180; Check(action().events == gp::Action(C::OverlayNext), "overlay cycle repeat interval");
    s.leftTrigger = 0;
    Check(action().events == 0, "releasing LT before Right cannot navigate");
    s.buttons = 0; action(); s.buttons = gp::Right;
    Check(action().events == gp::Action(C::NavRight), "plain Right rearms after release");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::Left;
    Check(action().events == gp::Action(C::OverlayPrevious), "LT+Left selects previous overlay");
    s.buttons |= gp::Right;
    Check(action().events == 0, "opposite overlay cycle directions cancel");
    s.buttons = 0; action(); s.rightTrigger = 200; s.buttons = gp::Right;
    Check(gp::ResolveDefault(s.buttons, true, true).actions == gp::Action(C::BuildingNext) && action().events == 0,
          "both triggers plus Right keep building selection, without overlays or navigation");
    s.rightTrigger = 0;
    Check(action().events == 0, "releasing RT first cannot fall through to overlay cycling");
    extra.Reset(); s = {true, gp::LeftStick, 0};
    Check(action().events == 0 && action().events == 0, "stick click held at reconnection requires neutral");
    s.buttons = 0; action(); s.buttons = gp::LeftStick;
    Check(action().events == gp::Action(C::ToggleOverlay), "stick click rearms after neutral");
    s.buttons = 0; action();
    s.buttons = gp::LB;
    Check(action().events == gp::Action(C::Pause) && action().events == 0, "LB pause once on press");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::LB;
    Check(action().events == gp::Action(C::Slower), "LT+LB suppresses pause");
    time += 349; Check(action().events == 0, "speed initial repeat delay");
    ++time; Check(action().events == gp::Action(C::Slower), "speed repeats at 350ms");
    time += 180; Check(action().events == gp::Action(C::Slower), "speed repeats every 180ms");
    s.leftTrigger = 0;
    Check(action().events == 0, "releasing LT first cannot pause");
    s.buttons = 0; action(); s.buttons = gp::LB;
    Check(action().events == gp::Action(C::Pause), "fresh LB rearms pause");
    s.buttons = 0; action(); s.leftTrigger = 200; s.buttons = gp::RB;
    Check(action().events == gp::Action(C::Faster), "LT+RB speeds up");
    s.buttons |= gp::LB;
    Check(action().events == 0, "opposite speed actions cancel");
    s = {true, 0, 0}; action();
    s.leftTrigger = 200; s.rightX = -24000; s.rightY = 13000;
    auto turn = action();
    Check(turn.events == gp::Action(C::MapLeft) && !turn.wheel && !turn.arrows, "LT+RS left rotates without zoom or pan");
    time += 1000;
    Check(action().events == 0, "holding the stick does not repeat rotation");
    s.rightX = s.rightY = 0; action(); s.rightX = 24000;
    Check(action().events == gp::Action(C::MapRight), "LT+RS right rotates right");
    s.rightX = 0; action(); s.buttons = gp::RightStick;
    Check(action().events == gp::Action(C::MapNorth) && action().events == 0, "LT+RS faces north once per click");
    s = {true, gp::RightStick, 200}; action();
    Check(action().events == 0, "RT does not face north");
    extra.Reset(); s.rightTrigger = 0; action(); s.leftTrigger = 200;
    Check(action().events == 0, "right stick held on reconnect requires neutral");
    s = {true, 0, 0}; action(); s.buttons = gp::X;
    Check(action().events == gp::Action(C::Pick) && action().events == 0, "X picks once");
    s.buttons = 0; action(); s = {true, gp::X, 200};
    Check(action().events == 0, "RT+X never picks");
    s.rightTrigger = 0;
    Check(action().events == 0, "RT released first never falls through to pick");
    s.buttons = 0; action(); s.buttons = gp::X;
    Check(action().events == gp::Action(C::Pick), "new X after release picks");
    s = {true, 0, 0}; action(); s.buttons = gp::Y;
    Check(action().events == gp::Action(C::Rotate) && action().events == 0, "Y rotates once per press");
    s.buttons = 0; action(); s = {true, gp::Y, 200};
    Check(action().events == 0, "RT+Y roadblock suppresses rotate");
    s.rightTrigger = 0;
    Check(action().events == 0, "releasing RT before Y does not rotate");
    s.buttons = 0; action(); s.buttons = gp::Y;
    Check(action().events == gp::Action(C::Rotate), "fresh Y rearms rotation after RT chord");
    s = {true, 0, 0}; action(); s.leftTrigger = 200; s.buttons = gp::Up;
    Check(action().events == gp::Action(C::InformationPrevious), "LT+Up opens previous information window, no cursor navigation");
    time += 349; Check(action().events == 0, "information cycle initial delay");
    ++time; Check(action().events == gp::Action(C::InformationPrevious), "information cycle repeats at 350ms");
    time += 180; Check(action().events == gp::Action(C::InformationPrevious), "information cycle repeat interval");
    s.leftTrigger = 0;
    Check(action().events == 0, "releasing LT before DPAD cannot fall through to cursor navigation");
    s.buttons = 0; action(); s.buttons = gp::Up;
    Check(action().events == gp::Action(C::NavUp), "fresh plain DPAD rearms navigation after information chord");
    s = {true, 0, 0}; action(); s.leftTrigger = 200; s.buttons = gp::Down;
    Check(action().events == gp::Action(C::InformationNext), "LT+Down selects next information window");
    s.buttons |= gp::Up;
    Check(action().events == 0, "opposite information directions do not both open windows");
    s = {true, 0, 0}; action(); s.leftTrigger = s.rightTrigger = 200; s.buttons = gp::Up;
    const auto bothTriggers = gp::ResolveDefault(s.buttons, true, true);
    Check(bothTriggers.actions == gp::Action(C::CategoryPrevious) && bothTriggers.suppressed ==
          (gp::Action(C::InformationPrevious) | gp::Action(C::NavUp)), "both triggers: longest construction chord wins cleanly");
    Check(action().events == 0, "both triggers never open information or navigate");
    s.rightTrigger = 0;
    Check(action().events == 0, "RT release while LT+DPAD held does not fall through to information");
    s.buttons = 0; action(); s.buttons = gp::Up;
    Check(action().events == gp::Action(C::InformationPrevious), "fresh information chord rearms after construction");
    s = {true, 0, 0}; action(); s.buttons = gp::Down;
    Check(action().events == gp::Action(C::NavDown), "plain DPAD navigates");
    time += 349; Check(action().events == 0, "navigation initial delay");
    ++time; Check(action().events == gp::Action(C::NavDown), "navigation repeat at 350ms");
    time += 180; Check(action().events == gp::Action(C::NavDown), "navigation timed repeat");
    s.rightTrigger = 200;
    Check(action().events == 0, "RT+DPAD overrides navigation");
    s.rightTrigger = 0;
    Check(action().events == 0, "RT released before DPAD does not navigate");
    s.buttons = 0; action(); s.buttons = gp::Down;
    Check(action().events == gp::Action(C::NavDown), "fresh DPAD after release navigates");
    s.buttons |= gp::Right;
    Check(action().events == 0, "DPAD diagonal has no ambiguous navigation");
    s = {true, 0, 0}; action(); s.leftTrigger = 200; s.rightY = 20000;
    auto zoom = action();
    Check(zoom.wheel == 1 && zoom.arrows == 0, "LT right-stick up zooms without scrolling");
    time += 349; Check(action().wheel == 0, "zoom initial delay");
    ++time; Check(action().wheel == 1, "zoom timed repeat");
    s.rightY = -20000; Check(action().wheel == -1, "LT right-stick down zooms out");
    s.leftTrigger = 0; zoom = action();
    Check(zoom.wheel == 0 && zoom.arrows == 0, "LT release with stick held does not scroll");
    s.rightY = 0; action(); s.rightY = -20000;
    Check(action().arrows == gp::Down, "centering rearms ordinary stick scrolling");
    s.leftTrigger = 200; s.rightY = 0; s.rightX = 20000;
    Check(action().arrows == 0, "LT suppresses horizontal stick scrolling too");

    namespace nav = core::input::navigation;
    std::vector<nav::Rect> targets{{10, 10, 40, 20}, {10, 80, 40, 20}, {100, 10, 40, 20}, {10, 150, 40, 20}};
    Check(nav::Closest(targets, {30, 20}, 0, 1) == 1, "navigate from hovered control to next below");
    Check(nav::Closest(targets, {30, 20}, 1, 0) == 2, "right chooses button to the right");
    Check(nav::Closest(targets, {30, 20}, 0, -1) == -1, "no wrapping behind direction");
    Check(nav::Closest(targets, {30, 140}, 0, -1) == 1, "starts from current mouse even between controls");
    Check(nav::Closest(targets, {30, 20}, 0, 0) == -1 && nav::Closest({}, {}, 0, 1) == -1, "empty/zero navigation leaves mouse alone");
    std::vector<nav::Rect> angle{{90, -10, 20, 20}, {70, 70, 20, 20}};
    Check(nav::Closest(angle, {0, 0}, 1, 0) == 0, "PANE angular weight favours aligned control");
    // Load Saved Mission, Return to Roster, Resume Campaign.
    const std::vector<nav::Rect> campaign{{359, 468, 354, 50}, {79, 625, 354, 50}, {641, 625, 354, 50}};
    Check(nav::Closest(campaign, {818, 650}, -1, 0) == 1, "Resume Campaign left reaches Return to Roster");
    Check(nav::Closest(campaign, {256, 650}, 1, 0) == 2, "Return to Roster right reaches Resume Campaign");
    Check(nav::Closest(campaign, {818, 650}, 0, -1) == 0, "Resume Campaign up still reaches Load Saved Mission");
    std::vector<nav::Rect> vertical{{39, 49, 2, 2}, {-1, 146, 2, 2}};
    Check(nav::Closest(vertical, {0, 0}, 0, 1) == 1, "aligned target wins just below the 3x threshold");
    vertical[1].y = 148;
    Check(nav::Closest(vertical, {0, 0}, 0, 1) == 0, "nearby diagonal wins beyond the 3x threshold");
    std::vector<nav::Rect> nested{{0, 0, 300, 300}, {10, 10, 20, 20}, {10, 60, 20, 20}};
    Check(nav::Closest(nested, {20, 20}, 0, 1) == 2, "smallest hovered control supplies directional edge");
    std::vector<nav::Rect> ties{{20, -20, 10, 10}, {20, 10, 10, 10}};
    Check(nav::Closest(ties, {0, 0}, 1, 0) == 0, "equal scores have stable table order");

    // Exercise the real polling/output glue with fake OS sinks: no cursor, key or mouse event reaches Windows.
    const gp::OutputSystem output{&Clock, &Active, &Move, &Mouse, &Wheel};
    const gp::Context context{&InputOn, &ScrollOn, &Command, &ZoomOn, &SecondaryAction, &DialogOpen};
    gp::SetReaderForTest(&RuntimeRead, &Rumble);
    gp::SetOutputForTest(&output); gp::Configure(&context);
    gp::SetWindow(reinterpret_cast<void *>(1), &Key);
    runtime = {true, 0, 0}; gp::Update();
    commands.clear(); runtime.leftTrigger = 200; runtime.buttons = gp::Menu; gp::Update();
    Check(commands.size() == 1 && commands.back() == C::MissionGoals, "goals event above bit 31 reaches command callback");
    runtime = {true, 0, 0}; gp::Update(); runtime.buttons = gp::RB; gp::Update();
    Check(commands.size() == 2 && commands.back() == C::Messages, "Messages event above bit 31 reaches command callback");
    runtime = {true, 0, 0}; gp::Update(); commands.clear();
    runtime.buttons = gp::A; clockNow += 16; gp::Update();
    Check(mouseEdges.size() == 1 && mouseEdges[0].button == gp::LeftMouse && mouseEdges[0].down,
          "output sends one left down for A");
    clockNow += 16; gp::Update();
    Check(mouseEdges.size() == 1, "output never repeats a held mouse down");
    runtime.leftX = 32767; clockNow += 16; gp::Update();
    Check(movedX > 0 && movedY == 0, "pointer delta reaches the cursor output");
    runtime.leftX = 0; runtime.rightX = 20000; clockNow += 16; gp::Update();
    Check(keyEdges.size() == 1 && keyEdges[0].button == 0x27 && keyEdges[0].down && gp::Held(0x27),
          "right stick sends right key down and exposes its async held state");
    clockNow += 16; gp::Update();
    Check(keyEdges.size() == 1, "held virtual arrow does not spam key messages");
    clockNow += 40; gp::Update();
    Check(keyEdges.size() == 2 && keyEdges.back().down, "held arrows repeat at a bounded rate for classic scrolling");
    runtime.rightX = 0; clockNow += 16; gp::Update();
    Check(keyEdges.size() == 3 && !keyEdges.back().down && !gp::Held(0x27), "centering stick sends key up");
    runtime.rightY = 20000; clockNow += 16; gp::Update();
    front = false; gp::LostFocus();
    Check(mouseEdges.size() == 2 && !mouseEdges.back().down && !keyEdges.back().down && !gp::Held(0x26),
          "focus loss releases owned mouse and keyboard states immediately");
    gp::Update();
    Check(!gp::CurrentState().connected, "background input is hidden from the construction layer");
    front = true; runtime = {true, 0, 0}; clockNow += 16; gp::Update();
    runtime = {true, gp::B, 200}; clockNow += 16; gp::Update();
    Check(mouseEdges.size() == 2, "RT+B emits no right mouse down");
    runtime.rightTrigger = 0; clockNow += 16; gp::Update();
    Check(mouseEdges.size() == 2, "RT release while B held emits no fallback mouse event");
    runtime.buttons = 0; gp::Update(); runtime.buttons = gp::B; gp::Update();
    Check(mouseEdges.size() == 3 && mouseEdges.back().button == gp::RightMouse && mouseEdges.back().down,
          "released B can start a fresh right click");
    inputOn = false; gp::Update();
    Check(mouseEdges.size() == 4 && !mouseEdges.back().down, "disabling controls releases the right button");
    inputOn = true; runtime = {true, 0, 0}; clockNow += 16; gp::Update();
    runtime.buttons = gp::LB; gp::Update(); gp::Update();
    Check(commands.size() == 1 && commands.back() == C::Pause, "runtime dispatches pause command once");
    runtime.buttons = 0; gp::Update(); runtime.buttons = gp::Up; gp::Update();
    Check(commands.size() == 2 && commands.back() == C::NavUp, "runtime dispatches DPAD navigation");
    runtime.buttons = 0; gp::Update(); runtime.leftTrigger = 200; runtime.rightY = 20000; gp::Update();
    Check(wheelNotches == 1 && !gp::Held(0x26), "runtime wheel sink receives zoom without arrows");
    zoomOn = false; clockNow += 400; gp::Update();
    Check(wheelNotches == 1, "context blocks wheel over non-city UI");
    runtime = {true, 0, 0}; gp::Update();
    scrollOn = false;
    runtime.rightY = -20000; gp::Update();
    Check(wheelNotches == 0 && !gp::Held(0x28), "dialog list: right stick down sends a wheel notch without LT");
    clockNow += 349; gp::Update();
    Check(wheelNotches == 0, "dialog list: delay before scrolling again");
    ++clockNow; gp::Update();
    Check(wheelNotches == -1, "dialog list: holding the stick repeats wheel input");
    runtime.rightY = 20000; gp::Update();
    Check(wheelNotches == 0 && !gp::Held(0x26), "dialog list: reversing the stick scrolls up immediately");
    runtime.leftX = 20000; clockNow += 350; gp::Update();
    Check(wheelNotches == 1, "dialog wheel continues regardless of cursor position");
    clockNow += 180; gp::Update();
    Check(wheelNotches == 2, "dialog wheel repeats every 180 ms after the initial delay");
    scrollOn = true; clockNow += 400; gp::Update();
    Check(wheelNotches == 2 && !gp::Held(0x26), "closing a dialog stops wheel input and requires centering before panning");
    runtime = {true, 0, 0}; gp::Update();
    mouseEdges.clear();
    runtime.leftTrigger = runtime.rightTrigger = 200; gp::Update(); gp::Update();
    Check(mouseEdges.size() == 1 && mouseEdges.back().button == gp::MiddleMouse && mouseEdges.back().down,
          "both triggers hold middle mouse without repeated presses");
    const double dragStart = movedX;
    runtime.leftX = 32767; clockNow += 16; gp::Update();
    Check(movedX > dragStart && mouseEdges.size() == 1 && !gp::Held(0x27),
          "left stick moves the pointer while middle mouse stays held for city dragging");
    runtime.leftX = 0;
    runtime.leftTrigger = 0; gp::Update();
    Check(mouseEdges.size() == 2 && !mouseEdges.back().down, "releasing LT releases middle mouse");
    runtime.leftTrigger = 200; gp::Update(); runtime.rightTrigger = 0; gp::Update();
    Check(mouseEdges.size() == 4 && !mouseEdges.back().down, "releasing RT releases middle mouse");
    runtime.rightTrigger = 200; gp::Update(); gp::LostFocus();
    Check(mouseEdges.size() == 6 && !mouseEdges.back().down, "focus loss releases middle mouse");
    runtime = {true, 0, 0}; gp::Update(); mouseEdges.clear();
    runtime.buttons = gp::A; gp::Update();
    Check(mouseEdges.size() == 1 && mouseEdges.back().button == gp::LeftMouse && mouseEdges.back().down,
          "A over the city map sends left down");
    scrollOn = false; gp::Update();
    Check(mouseEdges.size() == 1, "opening a dialog while A held retains left click without another press");
    runtime.buttons = 0; gp::Update();
    Check(mouseEdges.size() == 2 && mouseEdges.back().button == gp::LeftMouse && !mouseEdges.back().down,
          "A releases left mouse in the opened dialog");
    runtime.buttons = gp::A; gp::Update();
    Check(mouseEdges.back().button == gp::LeftMouse && mouseEdges.back().down,
          "fresh A in a dialog sends left down");
    scrollOn = true;
    runtime.leftX = 32767; clockNow += 16;
    const double leftDragStart = movedX;
    gp::Update();
    Check(mouseEdges.size() == 3 && movedX > leftDragStart, "left stick moves the pointer while A retains left drag");
    runtime.leftX = 0;
    runtime.buttons = 0; gp::Update(); mouseEdges.clear();
    runtime.buttons = gp::A | gp::B; gp::Update();
    Check(mouseEdges.size() == 2 && mouseEdges[0].button == gp::LeftMouse && mouseEdges[0].down &&
              mouseEdges[1].button == gp::RightMouse && mouseEdges[1].down,
          "A and B press left and right mouse independently");
    runtime.buttons = gp::B; gp::Update();
    Check(mouseEdges.size() == 3 && mouseEdges.back().button == gp::LeftMouse && !mouseEdges.back().down,
          "releasing A releases left mouse while B remains held");
    runtime.buttons = 0; gp::Update();
    Check(mouseEdges.size() == 4 && mouseEdges.back().button == gp::RightMouse && !mouseEdges.back().down,
          "releasing B releases right mouse independently");
    runtime.buttons = gp::A; gp::Update(); gp::LostFocus();
    Check(mouseEdges.size() == 6 && !mouseEdges.back().down && mouseEdges.back().button == gp::LeftMouse,
          "focus loss releases A left click");
    gp::Update();
    Check(mouseEdges.size() == 6, "held A does not click again without neutral");
    runtime = {true, 0, 0}; gp::Update(); mouseEdges.clear(); secondaryQueries = 0;
    secondaryConsume = true; runtime.buttons = gp::B; gp::Update();
    Check(secondaryQueries == 1 && mouseEdges.empty(), "B map return is consumed without native right click");
    secondaryConsume = false; gp::Update();
    Check(secondaryQueries == 1 && mouseEdges.empty(), "held B cannot right-click the city after returning from map");
    runtime.buttons = 0; gp::Update();
    Check(mouseEdges.empty(), "consumed B release creates no orphan mouse up");
    runtime.buttons = gp::B; gp::Update();
    Check(secondaryQueries == 2 && mouseEdges.size() == 1 && mouseEdges.back().down,
          "fresh B in city or open menu remains a normal right click");
    secondaryConsume = true; gp::Update();
    Check(secondaryQueries == 2 && mouseEdges.size() == 1, "closing a menu while holding B does not also leave the map");
    runtime.buttons = 0; gp::Update();
    Check(mouseEdges.size() == 2 && !mouseEdges.back().down, "menu B releases its original right click");
    mouseEdges.clear(); secondaryQueries = 0;
    runtime = {true, gp::B, 200}; gp::Update();
    runtime.rightTrigger = 0; gp::Update();
    Check(secondaryQueries == 0 && mouseEdges.empty(), "RT+B and RT-first release never invoke map return");
    runtime.buttons = 0; gp::Update(); runtime.buttons = gp::B; gp::Update(); gp::LostFocus();
    Check(secondaryQueries == 1 && mouseEdges.empty(), "focus loss after consumed B sends no mouse events");
    gp::Update();
    Check(secondaryQueries == 1, "held consumed B needs neutral after focus loss");
    runtime.buttons = 0; gp::Update(); runtime.buttons = gp::B; gp::Update();
    Check(secondaryQueries == 2, "fresh B rearms contextual action after focus loss");
    gp::Configure(nullptr); gp::SetOutputForTest(nullptr); gp::SetReaderForTest(nullptr);

    // Two sibling groups with variants, a forbidden item, a duplicate tool with a different slot, and a cycle.
    Add(0, 1, 1002); Add(0, 2, 55); Add(0, 3, 1003);
    Add(2, 1, 199); Add(2, 2, 198, false); Add(2, 3, 196); Add(2, 4, 197);
    Add(3, 1, 1004); Add(3, 2, 197);
    Add(4, 1, 1003); Add(4, 2, 194);
    const bc::Reader reader{&Tool, &Available, &Child};
    auto list = bc::Read(reader);
    Check(list.size() == 6, "flatten children, skip unavailable, terminate cycle");
    Check(list[0] == bc::Entry{2, 1, 199} && list[1].tool == 196 && list[2].tool == 197 && list[3].tool == 55,
          "native order preserved across groups");
    Check(list[4] == bc::Entry{4, 2, 194} && list[5] == bc::Entry{3, 2, 197}, "same tool at two slots remains distinct");
    Check(bc::Find(list, {3, 2, 197}) == 5, "remember exact variant");
    enabled[3][2] = false;
    list = bc::Read(reader);
    Check(bc::Find(list, {3, 2, 197}) == -1, "completed or removed variant disappears");
    Add(0, 4, 1048); Add(0, 5, 1063);
    Check(bc::Read(reader).size() == list.size(), "out-of-range child is ignored");
    Add(2, 32, 500);
    list = bc::Read(reader);
    Check(bc::Find(list, {2, 32, 500}) >= 0, "last of 32 one-based slots is included");
    const std::vector<bc::Entry> pick{{7, 1, 2}, {19, 1, 11}, {0, 1, 2}, {0, 2, 11}, {5, 1, 54}, {3, 1, 192}};
    Check(bc::FindTool(pick, 10) == 2 && bc::FindTool(pick, 17) == 3, "evolved housing picks base and skips partner IDs");
    Check(bc::FindTool(pick, 55) == 4 && bc::FindTool(pick, 192) == 5, "filled warehouse normalizes and ordinary building stays exact");
    Check(bc::FindTool(pick, 205) == -1, "unavailable picked building has no replacement");
    std::printf("PASS: gamepad and build catalog (%d checks)\n", checks);
    return 0;
}
