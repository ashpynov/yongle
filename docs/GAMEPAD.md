# Gamepad controls prototype

The XInput backend lives in `src/core/input/gamepad.cpp`. It dynamically loads the system's
`xinput1_4.dll` from System32, on the game thread, outside DllMain. No additional runtime DLL is shipped.
The first connected controller is retained until disconnected. Missing devices are scanned once per second.

Enable **Gamepad controls** in Options > General > Interface, or set
`[input] gamepad = on` in `emperor_engine.ini` (on by default in this prototype).
Gameplay labels come from the installed game resources; no controller-specific localization table is added.

| Hold RT and press | Action |
| --- | --- |
| D-pad Up / Down | Previous / next available building category |
| D-pad Left / Right | Previous / next building, including nested variants in native menu order |
| X | Road |
| Y | Roadblock |
| B | Clear land tool |
| A | Pick the building under the cursor, like X |

When construction is inactive, any RT+D-pad direction restores the last available building and its
category. With no saved choice, it starts with the first building in the selected category.
The next press or repeat moves in the requested direction. Releasing RT keeps the chosen tool active.
The D-pad repeats after 350 ms, then every 120 ms.
Building and category selection stops at the first/last available entry; it never wraps. Building selection
stays within its category, including when there are no available buildings in that category.
Pressing beyond an endpoint activates that endpoint if no tool is active, or recalls its notice if it is
already active. Existing placement variants are retained when only recalling the same endpoint.
Endpoint categories without available buildings are skipped. Category names use the game's category labels
(text group 88), including their installed translations, rather than the build-button tooltips.
Construction notices use native building-menu strips without an outer frame. The category and the building name
with coins and its current native cost are centred. Names stay complete; the wider row determines the strip width.
Each strip keeps half a line of vertical padding and about three letters of space on either side.
RT uses hysteresis (140 to engage, below 90 to release, on a 0..255 scale).
Buttons X/Y/B fire only when newly pressed with RT held. Release the controls after connecting a controller,
switching focus, or closing a dialog. Commands are ignored outside the city and while dragging a placement.

| Basic control | Action |
| --- | --- |
| Click Menu (Start) | Esc, including native dialogs and Yongle menus |
| Hold Menu for 1 second | Open the gamepad guide |
| LT + Menu | Open mission goals |
| RB | Open Messages |
| View (Back) | Open City Summary |
| LT + View | Open the China map |
| Left stick click | Toggle the current overlay, like Space |
| LT + D-pad Left / Right | Previous / next available overlay, with its name displayed for three seconds |
| Left stick | Mouse pointer, with a radial dead zone and a precision response curve |
| LT + Left stick | Move the pointer at three times the normal speed |
| Hold LT + RT and move the left stick | Drag the city map with Yongle's drag scrolling |
| A | On the city map with no placement selected: right mouse button (open building information). Otherwise left mouse button, held until released (drag roads and areas) |
| B | On the China map without another dialog/menu: return to the city. Otherwise right mouse button, held until released |
| Right stick in the city | Scroll the city, including diagonals |
| Right stick Up / Down in dialogs | Send mouse-wheel input anywhere in the dialog |
| D-pad | Move to the nearest control in that direction: button centre or the left quarter of a menu/list row |
| LT + right stick Up / Down | Mouse-wheel zoom in / out, over the city |
| LT + right stick Left / Right | Rotate the city one step per tilt |
| LT + right stick click (RS) | Face north |
| LB | Pause (`P`) |
| LT + LB / RB | Slower (`[`) / faster (`]`) |
| X or RT + A | Pick the building under the cursor for construction |
| Y | Rotate the selected placement as R does; RT+Y still selects a roadblock |
| LT + D-pad Up / Down | Open ministry information, then cycle previous / next report |
| LT + A | Open the Ministry of Religion |
| LT + X | Open the Ministry of Commerce |
| LT + Y | Open the Ministry of Workforce |

With `[gameplay] drag_scroll = on`, place the pointer over the city, hold both triggers and move
the left stick to drag the map. The triggers hold the middle mouse button until either is released.
Releasing without moving acts as a middle click and resets city zoom to 100%.

Moving the pointer with the stick or D-pad restores a hidden cursor after switching applications.
The cursor stays hidden during drag scrolling.
Cursor navigation follows PANEGamepad's directional proximity rule, from the current mouse position
(the outgoing edge if already over a button). A control directly in the path of the D-pad direction
gets three times its usual score. Button targets use their centres; text menu/list rows use
one quarter of their width from the left edge, halfway down. Only explicitly identified menu/list layouts use that
offset. Moving the cursor does not click the target.

In supported lists, D-pad Up/Down moves one entry at a time and scrolls the next entry into view.
Empty slots in the emperor and saved game lists are skipped. At the first or last entry, the D-pad
can move to controls outside the list. The same row navigation works in scrolling Yongle settings.
In ministry tables, Up/Down follows the current column and scrolls one row at the edge.
The visible god portraits in the Ministry of Religion can also be reached with D-pad directions,
with the cursor aimed at each portrait's centre. Mouse and stick movement remain available.
From the last commodity, Down can reach View Traders. Use View Commodities to return.
Opening a construction group (such as crops) with the gamepad moves the pointer to the centre of the first
available entry once the opening click is released. Opening it with the mouse leaves the pointer in place.
D-pad navigation also targets the centre of each row in these lists.

In dialogs, the right stick sends wheel input even when the pointer is outside the list.
Holding it repeats after 350 ms, then every 180 ms. Centre the stick after closing a dialog to resume panning.

It observes native button rectangles, menu-bar/drop-down layouts, and the existing Yongle options/pause
controls, with the current display scaling and information-window position. With no target in that
direction the mouse stays in place. Holding a direction repeats after 350 ms, then every 180 ms.
Reaching a button with plain D-pad cancels the city's active placement tool and its preview.
If no button was reached, the selected tool is retained. An A press keeps its original mouse-button
mapping until release, even if it opened another dialog in the meantime.
Map return consumes B until its release, so holding it cannot right-click the city afterwards. A B press
that closes a menu keeps its mouse-button mapping until released, without also returning from the map.
The contextual panel of a selected map city/army also keeps native right click first; a fresh B returns
to the city after it has been dismissed.
RT+B still has priority and never triggers map return, including when RT is released first.
RT+D-pad has priority; releasing RT first cannot trigger navigation until the D-pad is released.
LT+D-pad Up/Down restores the last ministry report and its subview independently of the construction
category. With no saved report, it opens the selected ministry's first view. Further presses cycle through the available
ministry/population reports in sidebar category order. Categories without a report (aesthetics) and locked
categories are skipped; selection stops at either end. Existing dialogs and mouse dragging are left alone. Holding the chord
repeats after 350 ms, then every 180 ms. Releasing LT first cannot fall through to plain D-pad navigation.
When both triggers are held, RT's construction selection has priority over information cycling.
Report subviews are individual steps: Population History -> Population Society -> Agriculture, and
Commerce Commodities -> Commerce Traders. Up traverses the same sequence in reverse, entering the last
subview of the previous report. Native state is
read on each press, including changes made using the report's own buttons. Switching subviews invokes those
checked native button handlers so graph and trade-list caches are rebuilt normally. Endpoints remain bounded.
LT+Left/Right cycles the native keyboard-accessible overlays in menu order, including water table and
the four religious overlays. Locked categories and layers rejected by the game are skipped; selection stops at either end.
An endpoint press displays its name again and enables it if it was hidden; a visible endpoint is never toggled off.
Cycling enables the selected overlay; if layers are hidden, it advances from the remembered layer.
The name uses the installed game's texts and is shown for three seconds below the top bar.
Left-stick click toggles once per press through the same native handler as Space. These overlay controls
only act in the city, without dragging or open dialogs. Both triggers keep building selection; releasing
a trigger first cannot fall through to overlay cycling or ordinary D-pad navigation.
The debug panel does not participate in navigation.
A short Menu press sends Esc on release. Holding Menu for one second replaces the Yongle pause menu
with a guide to basic controls, RT construction and LT city management. Tap Menu or B to close the guide.
View and LT+View use the checked native sidebar callbacks, cancel active placement, and leave unrelated
dialogs and dragging alone. Neither repeats while held. LT+View can also leave the visible City Summary.

Speed and zoom repeat after 350 ms, then every 180 ms. Releasing LT with LB still held never pauses.
After zooming or rotating, centre the right stick before panning or rotating again. X picks an available
building's base construction type (including evolved homes); empty ground, unavailable buildings and
special trade-partner entries leave the current tool unchanged. RT+X takes priority over X Pick,
including when RT is released first. The picked building is not placed until A is pressed.

**The longest matching combination has priority over overlapping shorter bindings.** RT+B never clicks the right
mouse button. Releasing RT while B remains held does not fall through to a right click; release B to rearm it.
Unrelated bindings can coexist. RT+A picks a building and suppresses A's mouse click until A is released,
including when RT is released first.
This rule is implemented by one shared binding resolver, also used by construction chords.

Mouse input works on menus and dialogs too. In the city, right-stick panning feeds both the
native game's key messages/polls and Yongle's smooth scrolling, without changing the physical keyboard state.
Held arrows repeat every 40 ms for classic scrolling, which consumes its key-down flags after each step.
A message-pump timer keeps input working on screens that do not call the city loop. Pointer speed follows elapsed
time and window height; long stalls are capped to avoid cursor jumps. The pointer stays within the game client.
Focus loss, disabling controls or disconnecting releases synthetic held states. Reconnection requires neutral controls.
Disable external Steam Input / controller-to-keyboard mappings to avoid duplicate input. Y rotates a selected placement
through the same native key/poll action as R, even if the keyboard action has been rebound.

Each newly detected controller receives two vibration pulses of 200 ms, separated by 150 ms, at half motor strength.
Timing is nonblocking. Losing focus, disconnecting or shutting down stops the motors immediately. A delayed update
does not replay missed pulses. XInputSetState is optional, so controllers without vibration still work.

The native placement preview remains on the map. A notice below the top bar displays two rows using the installed
game's strings and bitmap font: category in gold above the actual building in white, both aligned to the left
with the same inset. No position/count is shown. The notice fits its contents up to 360 pixels wide; long names
are shortened. Standalone road/clear/roadblock tools show only one left-aligned white row using their game string,
without a category or counter. Selecting a building/category,
using a quick tool or picking a building starts a three-second notice; pressing RT again recalls the active selection
for three seconds. Holding RT alone does not extend it. Hiding the notice preserves the selected building and its
position in the list. Mouse changes to the tool or its variant hide an obsolete notice. Building and overlay notices
share the top position: only the latest is shown.

`games/emperor/build_selection.cpp` owns all game addresses, guarded calls, context checks and drawing.
`games/emperor/build_catalog.cpp` bounds the traversal and preserves distinct menu/slot variants.
The catalog uses the game's prepared availability tables; unavailable mission and era entries are omitted.
Every new called function is checked against its expected bytes. A mismatch leaves construction controls disabled.
Present=original has no options painter and does not enable this prototype.

Build with the regular `proxy/ddraw/build.ps1`. Run `proxy/ddraw/run_tests.ps1` including `test_gamepad`,
which exercises chord precedence, blocked fall-through, pointer motion, dragging, arrow hysteresis, both vibration
pulses, focus, reconnection, device selection and menu traversal with unavailable variants and cycles.
The regular game-layer regression suite remains required.
Live game/controller testing is additionally needed for the native calls and every special monument variant.
