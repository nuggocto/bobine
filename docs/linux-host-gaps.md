# Linux host gaps in Blood 0.0.28

Verified against Blood `0.0.28` (`refs/tags/v0.0.28`, commit
`c3b7430d145ebedb7248e0b92a86780d14c8c211`) in `pkg/ui`.

Bobine declares the full UI contract today. Five Linux shell limitations in
Blood prevent parts of that contract from reaching the desktop. Headless
verification still covers Bobine's side of each gap.

| Gap | Where in Blood | Effect in Bobine | Workaround / Upstream |
| --- | --- | --- | --- |
| AT-SPI screen-reader bridge disabled | `pkg/ui/linux/a11y_linux.c:1-4`; `pkg/ui/linux/shell_linux.c:18-19, 2209-2213` | Semantic nodes and live regions do not reach Orca | Verified headlessly with `Scene.a11y`, `FakeShell`, and `OutlineText` ([anomalyco/blood#13154](https://github.com/anomalyco/blood/issues/13154)) |
| OS file drag-and-drop not wired | `pkg/ui/linux/wayland_linux.c:411-420, 423-434, 675-685`; `pkg/ui/linux/x11_linux.c` | Dropping a film from a file manager does nothing | In-app file browser (`Ctrl+O` or bare startup) and `bobine -- film.mkv` ([anomalyco/blood#13153](https://github.com/anomalyco/blood/issues/13153)) |
| No hidden OS pointer cursor | `pkg/ui/host/abi.blood:195-206` | The bottom bar hides, but the OS cursor stays visible in fullscreen | Bar still auto-hides ([anomalyco/blood#13152](https://github.com/anomalyco/blood/issues/13152)) |
| Shell-owned chords intercepted | `pkg/ui/linux/shell_linux.c:839-843` | Ctrl+Q, bare F11, and Ctrl+Super+F never reach app key dispatch | Reserved in `ShortcutMap.rebind`; capture cancels cleanly on `EV_QUIT` |
| Printable key repeats | `pkg/ui/linux/shell_linux.c:818-856` and `pkg/ui/step.blood:3030-3034` | Holding a printable shortcut can trigger it repeatedly | Bobine accepts rapid text input and suppresses explicit key repeats |

## Printable keys and repeat detection

Blood `0.0.28` on Linux sends plain printable keys as `EV_TEXT` without
a corresponding printable `EV_KEY_UP`. The host sets `MOD_REPEAT` and
`pkg/ui/window/core.blood:80-82` decodes it. The conversion to
`InputKind.Text` in `pkg/ui/step.blood:3030-3034` drops that metadata.
Bobine cannot distinguish OS repeats from rapid typing on that path
without dropping legitimate characters.

## Wheel events in custom lists

Wayland distinguishes continuous motion from notches in
`pkg/ui/linux/wayland_linux.c:897-918`. X11 sends 120 points per notch in
`pkg/ui/linux/x11_linux.c:1575-1586`. Neither Linux backend sets
`UI_WHEEL_PAGE`. The decoder in `pkg/ui/window/core.blood:630-642` preserves
`notch` and `page` on `ui.Input.Wheel`, but `pkg/ui/step.blood:3528-3541`
passes only `dx`, `dy` and `precise` to custom handlers through
`ui.InputKind.Wheel` (`pkg/ui/view.blood:1747`). Bobine accumulates precise
deltas and steps immediately on discrete events. Its virtualized rows
cannot distinguish page requests from other wheel events.

## AT-SPI screen-reader bridge disabled on Linux

`pkg/ui/linux/a11y_linux.c:1-4` states that the adapter is active only when
Wayland/XCB headers and `dbus/dbus.h` are present, and that `UI_CAP_A11Y`
stays gated off until full `org.a11y.Bus` AT-SPI2 object registration and
`siiva{sv}` signal payloads are wired. `pkg/ui/linux/shell_linux.c:18-19`
defaults `UI_LINUX_A11Y_ENABLED` to `0`, and lines `2209-2213` keep
`UI_CAP_A11Y` off unless that flag is enabled. Simply flipping the compile-time
flag is not sufficient because the D-Bus object registration and signal
payloads are incomplete.

Bobine still declares labels, roles, range values, radio and switch states, and
the polite live region for status changes. The tests in
`pipeline/player/player_a11y_tape_tests.blood` assert those nodes through
`Scene.a11y` and `FakeShell`, including incremental updates through `ui.Tape`.
Live Orca announcements wait on completing the AT-SPI2 adapter in Blood.

## OS file drag-and-drop not wired on Linux

Wayland rejects offered drag MIME types: `wl_clip_dd_enter` in
`pkg/ui/linux/wayland_linux.c:411-420` calls
`wl_data_offer_accept(id, ser, NULL)`. The destination drop handler
`wl_clip_dd_drop` (`423-434`, no-op at line 434) never reads a URI list, and the
source drag callbacks `wl_clip_ds_dnd_drop`, `wl_clip_ds_dnd_fin` and
`wl_clip_ds_action` (`675-685`) are no-ops. X11 (`pkg/ui/linux/x11_linux.c`) has no XDND implementation.

Bobine's in-app Blood file browser is the supported open path. It starts on
bare `bobine`, opens from `Ctrl+O`, and accepts keyboard, pointer, and wheel
input. A film can also be passed on the command line or through the desktop
entry's `Exec=bobine -- %f`.

Upstream note: in `wl_clip_dd_enter`, advertise `text/uri-list` and accept a
useful MIME type; on drop, read the URI list and emit a host drop event such as
`EV_DROP` with the path. Add an XDND client/selection implementation on X11.

## Slider semantics and Tab stops in Blood 0.0.28

`pkg/ui/a11y.blood:1011-1014, 1108-1117` records `describe_range` marks on
clickable controls but still gives them the `Button` role in `Scene.a11y`; the
range marks stay in `decl.marks` as `MARK_SLIDER`/`MARK_RANGE`, while delivered
semantics need an explicit textual value. Bobine therefore calls
`View.describe(0u8, ...)` on the scrubber and volume slider, so
`Scene.a11y.node(id)` carries a non-empty `value_len` and
`Scene.a11y.speak(id)` includes the formatted time or volume percentage.

`pkg/ui/routing/projection.blood:1086-1089` treats a non-scroll node with a non-zero
input mask (`View.on_input`/`on_input_masked`) as clickable, so every visible
handler node enters the Tab order. Bobine keeps pointer and wheel routing on
the single `"player-root"`/`"overlays"` handler and removes `on_input` from
inert containers (`"root"`, `"transport-bar"`, the menu scrim and panel
background), and it sizes `"overlays"` to zero when no overlay is open so it is
not a Tab stop while idle.

## No hidden OS pointer cursor variant

`ui.PointerCursor` in `pkg/ui/host/abi.blood:195-206` defines only:

- `Default`
- `Pointer`
- `Text`
- `ResizeEW`
- `ResizeNS`

There is no `Hidden` or `None` variant, so an app cannot ask the shell to hide
the OS pointer. Bobine hides the bottom transport bar after 3 seconds of
pointer idle during playback and reveals it on pointer movement or `Tab`.
Hiding the OS cursor itself in fullscreen needs a hidden cursor variant in
Blood.

Upstream note: add `PointerCursor.Hidden` and map it to a blank cursor on
X11/Wayland (and existing Mac/Windows backends). Keep the enum wire value
append-only.

## Shell-owned chords intercepted before `EV_KEY`

`pkg/ui/linux/shell_linux.c:839-843` handles three chords before emitting
`EV_KEY`:

- `Ctrl+Q` emits `EV_QUIT`, indistinguishable from the window close `[X]`
  button.
- Bare `F11` toggles fullscreen in the shell.
- `Ctrl+Super+F` toggles fullscreen in the shell.

Bobine reserves those chords in `ShortcutMap.rebind`, so the shortcuts editor
rejects them instead of storing an unreachable binding. If `EV_QUIT` arrives
while shortcut capture is active, Bobine cancels capture without quitting;
the same `EV_QUIT` path still closes the window normally outside capture.

Upstream note: emit `EV_KEY` for non-quit chords such as bare `F11` and
`Ctrl+Super+F`, or let the app opt out of shell-owned fullscreen chords. For
`Ctrl+Q`, either surface a distinct app-quit event or leave quit handling to
the app so it can choose not to quit during capture.
