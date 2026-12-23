# rise_tiles — Folonium

Personal KWin/Plasma 6 tiling setup, version controlled in one place.

Everything here is either source code or the installed service scripts. The
copies KWin loads are install artifacts and live outside this repo.

Fork of [Polonium](https://github.com/zeroxoneafour/polonium). Removed all the
engines and replaced them with custom rules, and added a bunch of shortcuts, a
reactive overview and a tiling saver script that persists your layout even after
logoff/shutdown.

## Why "Folonium"

It is Polonium with one letter moved: **F**olonium is the *fork* of
[Polonium](https://github.com/zeroxoneafour/polonium)

Folonium = follow + **नियम** (niyam, Sanskrit for *rule*)

## Credits

This repo is a fork; both halves come from other people's work.

- **[Polonium](https://github.com/zeroxoneafour/polonium)** — the tiling script
  by Vaughan Milliman ([zeroxoneafour](https://github.com/zeroxoneafour)).
  MIT licensed. Everything in `folonium/` builds on it.
- The classic overview in `folonium-overview/` is the scripted Folonium desktop
  grid by mj0x0. The touchpad gesture overview in
  `folonium-gesture-overview/` is the compiled effect written for this fork.

Local changes and the rule-based work are by
[Sreinumder](https://github.com/Sreinumder).

## What is in here

| Directory | What it is | Where it is used from |
| --- | --- | --- |
| `folonium/` | Folonium tiling script (Polonium v1.2.2) plus local changes) | installed copy in `~/.local/share/kwin/scripts/folonium` |
| `folonium-overview/` | Classic scripted overview: desktop cells, layout labels and MPRIS controls, opened by screen edge or shortcut | package in `~/.local/share/kwin/effects/foloniumoverview` |
| `folonium-gesture-overview/` | Compiled touchpad overview: continuous focus pointer, multi-level pinch, tabs, monocle and minimized windows | plugin in `~/.local/lib/qt6/plugins/kwin/effects/plugins/foloniumgestureoverview.so` |
| `folonium-saver/` | D-Bus saver service (`xyz.vaughanm.folonium`) that stores per-display state and relays overview commands to the tiling script | `~/.local/share/folonium-saver`, D-Bus activated |

`install.sh` installs both overviews and copies the script/saver into place, so
the running setup matches the working tree. They use separate effect ids
(`foloniumoverview` and `foloniumgestureoverview`) and can be enabled together.

## Install everything

```sh
./install.sh            # or: ./install.sh install
```
```sh
./install.sh uninstall  # keeps ~/.config/folonium/settings.json and kwinrc
```

The installer builds and installs the compiled gesture overview plugin,
installs the classic scripted overview package, enables both, turns on the
D-Bus saver, restarts the saver service and live-reloads the script. It also switches Kiri back to Plasma mode (if `kiri-mode` is installed)
and keeps Plasma's own overview effect out of the touchpad gesture. Folonium
then owns the tiling layout and the pinch gesture.

A new login is required once: KWin only scans the user plugin directory at
startup.

## Build and install the tiling script by hand

```sh
cd folonium
make build                  # copies src/index.ts into the package
make install                # kpackagetool6 --upgrade
```

Reload after installing (KWin caches QML documents per URL):

```sh
qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript folonium
qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.loadDeclarativeScript \
    ~/.local/share/kwin/scripts/folonium/contents/ui/main.qml folonium
qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.start
```

`start()` is not optional: a declarative script is only loaded until it runs,
and without it the script looks enabled but never publishes state.

If a file was added or renamed inside the package, KWin can keep reporting the
old path until it restarts. A full KWin/Plasma restart is the reliable fix.

## Install the gesture overview effect by hand

```sh
cmake -S folonium-gesture-overview -B /tmp/folonium-gesture-overview-build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local" \
  -DKDE_INSTALL_QTPLUGINDIR="$HOME/.local/lib/qt6/plugins"
cmake --build /tmp/folonium-gesture-overview-build -j"$(nproc)"
cmake --install /tmp/folonium-gesture-overview-build
```

KWin must see `~/.local/lib/qt6/plugins` in `QT_PLUGIN_PATH` at login;
`install.sh` writes `~/.config/environment.d/folonium.conf` for that.

## Saver service

`folonium-saver/folonium_saver.py` is started on demand by D-Bus
(`xyz.vaughanm.folonium`). It stores per-display engine state so layouts and
monocle survive logout.

## Layouts

Folonium tiles with one engine, and the engine takes its layouts as text. A
layout is written in a small slicing grammar:

- `[ ]` puts windows side by side in columns.
- `/ /` stacks them in rows.
- A bare number is that many windows stacked along the other axis.

So `[1 2]` is one window beside a column of two, and `/1 2/` is the same shape
rotated. The window count of a layout is the sum of its numbers. Layouts are
shown in this compact spelling, so a rotated `[1 2]` appears as `/1 2/` rather
than `/1 [1 1]/`.

Each KCM tab is a **layout set**. Write one or more layouts in a tab, separated
by spaces or newlines, so a single tab can cover several window counts. L1 is
the default set; pick another set from the layout menu. The largest layout in
the set that fits the open windows is used, and extra windows float. If no
layout in the set fits, all windows float.

**Split ratios** are shared by every layout and live in their own field above
the tabs: whitespace-separated options such as `2:1 3:2 1:1 2:3 1:2` for
two-child splits and `1:1:1 2:1:1 1:2:1 1:1:2` for three-child splits.
Horizontal and vertical splits keep separate selections; cycle them from the
layout menu or their shortcuts.

Repeated spellings that normalize to the same layout are dropped, but rotations
and reflections are kept as separate variants because they fill the slots in a
different order. A layout tiles as many windows as it has slots; any extra
windows float. Per-display settings such as mirror and rotate are in the layout
menu, and the KWin row there switches that display to KWin's own tiling and
back.

Rotate and mirror are independent and give four states. For `[1 2]` they are
`[1 2]` (base), `/1 2/` (rotated), `[2 1]` (mirrored), and `/2 1/` (rotated and
mirrored). Mirroring always uses the layout's own horizontal axis before the
rotation is applied, so with rotation on the mirror appears vertical on screen.

Note that layouts and ratios are parsed by **separate** fields, not mixed
together — see the next section.

## Monocle

Monocle uses the main-branch behaviour: every window on the desktop is a
full-screen window, stacked on top of the others. Focusing another window
brings it forward. The overview cannot use those identical geometries for
navigation, so only the full-screen monocle stack is expanded into synthetic
slots. Floating windows on the same desktop keep their real geometry and stay
visible above the stack according to the normal stacking order. Those slots are
assigned in a stable window-id order, so changing focus never reshuffles the
overview. Outside the overview, a three-finger pinch out toggles monocle for the
window under the cursor.

When a desktop holds a monocle stack, the all-desktop radial level gives every
window on that desktop its own desktop-sized cell instead of packing them into
one shared cell. That makes the stack read as separate desktops, and opening
such a desktop skips the single-desktop level 1. Windows outside the stack
(a fixed-size scrcpy mirror, for example) get a cell of their own too, fitted
at their own aspect ratio, instead of hiding behind the stacked windows.

## Minimized windows

Minimized windows stay in the tiling engine's order but are left out of the
visible tile layout. A `[1 1]` desktop therefore becomes `[1]` while one window
is minimized, and returns to `[1 1]` when the window is restored. The remaining
window expands instead of leaving an empty slot.

In the gesture overview, minimized windows are hidden by default so the
gesture only offers live workspace windows; `folonium-overview-settings
minimized on` puts them back, dimmed and badged. On the all-desktop level they
then sit in a compact shelf at the bottom of their desktop cell, so they do
not overlap the expanded active window. Selecting a minimized window restores
and focuses it. Window title bands also use a large app icon that overlaps the
top edge of the dark band. The classic scripted overview still shows minimized
windows (and scratchpad chips) as before.

## Scratchpad

Park as many windows as you like with `Folonium: Send or Unsend Active Window
to Scratchpad`; cycle them with `Folonium: Cycle Scratchpad Windows`, or toggle
stack slots directly with `Folonium: Toggle Scratchpad Window 1` through
`Toggle Scratchpad Window 4`. `Folonium: Toggle Scratchpad` shows or hides the
window last displayed, and `Folonium: Clone Active Window to Scratchpad` keeps
a tiled copy available to other desktops.

The scratchpad is persisted in `~/.config/folonium/settings.json` together
with each window's last overlay size and position, its pre-scratchpad floating
geometry, home desktop and application class/title (and, for browsers, the
active tab URL when Plasma Browser Integration can report it). After a script
reload or a full session restart the saved entries are matched back to the
restored windows by id first and then by application class/title, so a
scratchpad window returns to the same stack slot and size/position. Entries
whose application has not opened yet wait briefly during session restore and
are then dropped if the window never comes back. This needs the D-Bus saver
(`UseDBusSaver`) and the current `install.sh`; the store is only written by the
saver service.

The layout menu (`Folonium: Toggle Settings Menu`) lists the scratchpad slots
with their window titles, marks the shown one and has a ✕ button that takes a
window back out of the scratchpad.

Each numbered slot can have a launcher command (`Scratchpad 1 Command` …
`Scratchpad 4 Command` in the script settings, i.e. `ScratchpadCommand1..4` in
kwinrc). Pressing that slot's key while the slot is empty runs the command
through the saver; the first suitable window it opens is parked in that slot
and shown. Without a command an empty slot does nothing.

### Fullscreen windows

### Fullscreen windows

The tiling script does not react to fullscreen: a fullscreen window keeps its
tile slot, the other windows keep their tiles, and leaving fullscreen triggers
the usual rebuild that re-seeds the tile geometry. Monocle remains its own
toggle and never touches fullscreen.

Both overviews present a desktop that has a fullscreen window with a tiled
preview instead of the real geometry, so every window on that desktop stays
visible: the gesture overview expands the desktop into synthetic slots, and
the classic overview previews the desktop's saved tiled shape. Minimized
windows keep their shelf/chips whenever the overview is showing them (the
classic overview always does; the gesture needs `minimized on`).

## Picture-in-picture and ghost windows

Picture-in-picture windows never take a tile. KWin reports xx-pip windows
(Chromium, Helium) with a Normal type in the popup layer that never wants
input, and Firefox-style browsers use a regular toplevel titled exactly
`Picture-in-Picture`; Folonium detects both and, by default:

- leaves the window floating where KWin placed it, kept above the tiled
  windows (`PictureInPictureFloating`),
- puts it on all desktops (`PictureInPictureAllDesktops`; xx-pip windows
  already are),
- ghosts it (next paragraph).

The tiling toggle can still tile a PiP window by hand afterwards. All three
switches and the ghost opacity (`GhostOpacityPercent`, default 15) are in the
Folonium settings dialog (Windows tab).

**Ghost windows** stay on top but fade to the ghost opacity while the cursor
is over them, so the window underneath stays readable; moving the cursor away
restores the previous opacity. PiP windows ghost automatically when
`PictureInPictureGhost` is on, and any window can be ghosted with the
`Folonium: Toggle Ghost (Fade Under Cursor) for Active Window` shortcut
(unbound by default — assign it in System Settings → Shortcuts). Ghosting a
tiled window floats it first so it really sits over the others; toggling
again restores opacity and stacking.

One limit to know: KWin always hit-tests the topmost window, so clicks still
land on the ghost window itself. A window's input region belongs to the
client, and KWin scripts and effects have no click-through switch — the fade
is the see-through half of "cursor goes behind it", not literal passthrough.

In the gesture overview, windows that are on every desktop get the centre
cell at the all-desktop level and up, labelled "All desktops", instead of
belonging to one desktop's cell. `folonium-overview-settings sharedcenter off`
restores the old grouping. The classic overview is unchanged: there a shared
window appears in every desktop cell, as it does on the real desktops.

## Touchpad gesture

One gesture does everything:

- **Pinch** is the full zoomable overview:

1. **Pinch three fingers in** — level 1: a small pinch starts the windows
   shrinking, then the overview settles fully into level 1. A desktop with a
   single window jumps straight to level 2 instead.
2. **Keep pinching in** — level 2: the existing desktops that have windows are
   packed into close cells with their own wallpaper and number. Empty desktops
   are left out entirely, including the current one when the gesture starts
   from an empty desktop. The real windows themselves shrink into the overview;
   there is no black fade frame in either direction.
3. **Pinch in further** — level 3: Plasma activities are packed into cells and
   the whole activity grid is pulled further away. Each activity cell shows all
   of that activity's populated desktops as nested sub-cells, so level 3 really
   shows every desktop instead of only one per activity.
4. **Pinch out over the selected window (from level 1 or 2)** — state 0: the
   window's tabs are arranged in a grid over its live preview. The virtual
   pointer moves over the grid spatially, so diagonal and arbitrary movement
   select the tab under it. The selected tab is switched in the background and
   the preview follows it. The preview keeps the window's original aspect ratio
   and is never cropped. Entering from level 1 is a translation; entering from
   level 2 is a scale plus translation. Releasing keeps that tab.

   Entering state 0 needs a pinch-out past `1.02` scale; returning to state 1
   needs pinching back below `0.94`, so the gesture distance has to be crossed
   back well past the entry point.
5. **Move while pinched** — an accelerated virtual focus pointer follows the
   raw gesture delta. Selection is the window nearest the pointer, so
   horizontal, vertical and diagonal movement all work.
6. **Relax the pinch while pointing at another desktop** — the overview zooms
   back into that desktop at level 1 and keeps the selected window highlighted.
   A desktop with only one window stays in level 2 instead of opening a
   pointless single-window level 1. Pinching in again can return to level 2.
   The exit animation plays on the selected window's desktop, not the one the
   gesture started from.
7. **Lift the fingers** — the selected window is focused and the pointer moves
   onto it. Releasing before the gesture has meaningfully opened cancels it
   instead, so tiny accidental pinches do nothing.

### State 0 tab prerequisites

Tabs are read through AT-SPI by the installed `folonium-tabs` helper. The
overview enables the accessibility bus itself, but the applications must expose
their tab bars:

- **Helium** needs `--force-renderer-accessibility`. `install.sh` adds it to
  `~/.config/helium-browser-flags.conf`; restart Helium once.
- **LibreWolf** works once the AT-SPI bus is enabled; restart it if its tabs do
  not appear.
- **Dolphin** works once the AT-SPI bus is enabled; restart it if necessary.

The small clock-layout tab pills now use compact cards, so the tab title no
longer fills the centre of the ring. Tab extraction is app-side state, so a
window with no exposed AT-SPI tab list does nothing on the tab gesture and stays
in the current level. Tab lists are
cached in the background, so the grid and preview appear immediately.

Tab titles come from AT-SPI. The provider matches the specific KWin window by
PID, title and frame geometry, so multiple browser windows with the same process
get their own tab lists. Favicons, URLs, tab activation and the currently
playing media tab are combined from Plasma Browser Integration when it has data
for the selected browser window. PBI activation is used directly, which keeps
switching fast; AT-SPI is the fallback. Cached favicon PNGs live under
`~/.cache/folonium/tab-icons`. When no favicon is available, the app icon is
used, and per-tab screenshots are intentionally not implemented.

Helium works when accessibility is enabled. LibreWolf needs the Plasma Browser
Integration extension enabled in its profile; the installer has placed it there
and set the profile to allow sideloaded extensions, so restarted LibreWolf
should pick it up. PBI sometimes only exposes the currently focused browser
window's tabs; favicons for other browser windows then fall back to the app
icon.

System Settings and Vesktop do not expose a page-tab list, so they stay in the
current level unless a dedicated provider is added for their internal
navigation.

The level thresholds include hysteresis: entering a level is easy, while
leaving it or moving deeper after the pointer has selected a window needs a
little more pinch. There is no quick-switch mode, no arrow chips and no
persistent overview state: the gesture is over when the fingers are lifted.
Only the current gesture matters. If there is only one window in total, the gesture does nothing,
because there is nothing to choose.

If kitty's quick-access panel is running, the overview hides it when the
overview opens, so it does not sit on top of the overview. It stays hidden
afterwards; use the panel's toggle key to bring it back.

Outside the overview, a **three-finger pinch out** toggles monocle for the
window under the cursor.

Monocle windows all share the full-screen geometry, so the overview lays them
out in its own slot grid for the gesture. The real monocle layout is unchanged:
every window on that desktop is a full-screen window.

The overview is drawn by the compiled `folonium-overview` effect. It reads the
raw touchpad pinch from KWin, so movement is continuous and does not go through
InputActions. The three-finger swipe brightness/volume/alt-tab bindings are
unchanged and work normally outside the overview.

`install.sh` also switches Kiri to Plasma mode, disables Plasma's overview
effect and makes sure the InputActions KWin effect is enabled with the
`kwin_gesturesEnabled` key.

## Gesture overview settings

The gesture overview reads its settings from kwinrc under
`[Effect-foloniumgestureoverview]`. The classic scripted overview keeps its own
settings under `[Effect-foloniumoverview]` and its normal KWin configuration
dialog. The installed helper writes the gesture keys and asks KWin to
reconfigure, so no logout is needed for these:

```sh
folonium-overview-settings show
folonium-overview-settings numbers off   # hide desktop numbers
folonium-overview-settings titles off    # hide window title/icon bands
folonium-overview-settings padding 0     # gap around desktop cells, 0..96
folonium-overview-settings gap 2         # extra gap around each window, 0..32
folonium-overview-settings design compact|balanced|spacious|minimal
folonium-overview-settings layout grid|clock
folonium-overview-settings gesture full|single
folonium-overview-settings cursor on|off   # warp pointer to the selected window
folonium-overview-settings sharedcenter on|off  # all-desktop windows in centre cell
folonium-overview-settings minimized on|off     # show minimized windows (default off)
folonium-overview-settings scratchpad on|off    # show scratchpad windows (default off)
```

Defaults are numbers on, titles on, minimized off, scratchpad off, padding `8`,
window gap `2` and `clock` layout. Scratchpad windows and minimized windows are
excluded from the touchpad gesture unless those two switches are turned back
on; the classic overview keeps its own separate scratchpad strip/minimized
chips. Use `layout grid` for the packed grid and `layout clock` for the
radial/clock arrangement. The clock layout solves the largest non-overlapping
cell for the item count, so two desktops or windows grow to nearly half the
screen each instead of leaving a small ring in the middle; exactly four items
use a 2x2 quadrant grid for a more compact fill. `gesture full` keeps
all pinch levels and tabs; `gesture single` opens one fixed desktop/monocle
level and ignores level and tab changes. `cursor off` keeps the pointer where
it is instead of moving it to the selected window. The same switches are on the
effect's own page in System Settings → Desktop Effects → Folonium Gesture
Overview. The `design` presets
set padding, gap and numbering in one step. Each window also reserves about 2%
per side, so the selected-window scale stays inside its own space instead of
overlapping its neighbours. The selection pointer gives small windows more
gravity: they are easier to acquire and resist being handed over to a much
larger neighbour. Title bands hide automatically on very small windows.

## Notes

- Plasma 6 Wayland only; X11 is not supported.
- Engine state per display lives in `~/.config/folonium/settings.json`.
- Script/effect enable flags and engine options live in `~/.config/kwinrc`.
- Renamed from Polonium: the plugin keywords are now `folonium` and
  `foloniumoverview`, so old `[Script-polonium]` / `[Effect-betteroverview]`
  config groups are left behind unused until you copy them across.
- Shortcut names changed to `Folonium: …`. Rebind them under System Settings →
  Shortcuts if the old `Polonium: …` entries kept your keys.
- To clean up all unused keyboard shortcuts (dead `Polonium: …` entries
  and any other stale bindings), run:
  ```
  qdbus org.kde.kglobalaccel /component/kwin org.kde.kglobalaccel.Component.cleanUp
  ```
    - Firefox based browser might show two separate media. You should set `media.hardwaremediakeys.enabled` flag to false.
