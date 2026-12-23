# Folonium

Personal KWin/Plasma 6 tiling setup, version controlled in one place.

## Demo
![Demo GIF](tiling_showcase.gif)

Installing:
```bash
./install.sh
```

Uninstalling:
```bash
./install.sh uninstall
```
## What makes this unique
- A rule based approach to tiling rather than a strict pattern like binary tree, dwindle.
  - \[1 2\] respresents a row of windows where each number represents number of windows to be stacked. Similarly, \\1 2\\ represents the same but rotated -90 degrees.
    ```
                [1 2]                         /1 2/
    ┌─────────────┬─────────────┐ ┌───────────────────────────┐
    │             │             │ │                           │
    │             ├─────────────┤ ├─────────────┬─────────────┤
    │             │             │ │             │             │
    └─────────────┴─────────────┘ └─────────────┴─────────────┘
    ```
  - You can define the rules or layouts for every number of windows just in plain text in the config:
    ```
    [1]
    [1 1]  /1 1/
    [1 2]  [1 1 1]  /2 1/
    [2 2]  [1 2 1]  [1 1 2]  [1 3]  [1 1 1 1]
    [2 1 2]  [1 2 2]  /2 3/  [1 1 1 1 1]
    ```
    (if there is no layout for n number of windows then the surplus window will go floating)
  - One more thing you can define is the ratios at which want your windows to be split at:
    ```
                 1:1                                2:1
    ┌─────────────┬─────────────┐ ┌──────────────────┬────────┐
    │             │             │ │                  │        │
    │             │             │ │                  │        │
    │             │             │ │                  │        │
    └─────────────┴─────────────┘ └──────────────────┴────────┘
    ```
    And also define them within the config:
    ```
    2:1  3:2  1:1  2:3  1:2
    1:1:1  2:1:1  1:2:1  1:1:2
    1:1:1:1  2:1:1:1  1:2:1:1  1:1:2:1  1:1:1:2
    ```
  - You can cycle between the layouts, cycle the ratio for vertical or horizontal split using a shortcut key or the toggle menu.
  - You can also apply transform to modify current layout:
    | Transformation | no mirror | mirror |
    | :------------- | :-------- | :----- |
    | **no rotate**  | [1 2]<br><pre>┌───┬───┐<br>│   │   │<br>│   ├───┤<br>│   │   │<br>└───┴───┘</pre> | [2 1]<br><pre>┌───┬───┐<br>│   │   │<br>├───┤   │<br>│   │   │<br>└───┴───┘</pre>  |
    | **rotate**     | /1 2/<br><pre>┌───────┐<br>│       │<br>├───┬───┤<br>│   │   │<br>└───┴───┘</pre> | /2 1/<br><pre>┌───┬───┐<br>│   │   │<br>├───┴───┤<br>│       │<br>└───────┘</pre>  |
  - Other than that you can:
    - cycle the order of windows
    - toggle monocle layout
    - toggle floating for active window
    - picture-in-picture windows (KWin xx-pip, plus Firefox-style toplevels
      titled "Picture-in-Picture") float by default on all desktops, kept
      above the tiles, instead of taking a tile
    - ghost mode: a window (PiP by default, any window via the
      `FoloniumToggleGhostWindow` shortcut) stays on top but fades to a
      configurable opacity while the cursor is over it, so the window below
      stays readable. KWin hit-tests the topmost window, so clicks still
      land on the ghost itself — there is no script click-through
    - toggle tiling entirely
    - Define different sets of config like above.
  - Monocle stacks every window on the desktop as a full-screen window, like
    the main branch. The gesture overview gives that stack a traversable slot
    grid, and the all-desktop level gives each stacked window its own
    desktop-sized cell. Pinch-out outside the overview toggles monocle for the
    window under the cursor.
  - It uses a saver script that saves all the tiling state of each screen and desktop and remembers it. so the state persists even after logout/shutdown.
- It features a gesture-driven spatial window overview:
  - Pinch three fingers in to zoom the current desktop's windows out. A
    single-window desktop goes straight to the all-desktop state.
  - Keep pinching to show the existing desktops that have windows in close
    cells; empty desktops are left out.
  - Pinch further to show Plasma activities as cells, each with all of that
    activity's populated desktops as nested sub-cells. The activity grid is
    pulled further away than the desktop grid, and level 3 is skipped when no
    other activity has windows.
  - From state 1 or 2, pinch out over a window to see its tabs in a grid over
    the live preview. The virtual pointer selects spatially, tabs switch in the
    background, and releasing keeps the selected one. The preview keeps the
    window's original ratio and is never cropped. Plasma Browser Integration
    supplies favicons, URLs, fast activation and the playing-media tab when it
    has data; otherwise cards fall back to the app icon. Apps with no exposed
    tab list do nothing. Tabs are provided through AT-SPI; Helium needs
    `--force-renderer-accessibility`, LibreWolf and Dolphin expose tabs once
    accessibility is enabled.
  - While pinched, an accelerated virtual focus pointer follows the raw gesture
    delta, so horizontal, vertical and diagonal movement all select a window.
  - Relax the pinch while pointing at another desktop to zoom back into that
    desktop and keep the selected window.
  - Release to focus the selected window and move the pointer onto it. No
    quick-switch mode and no persistent overview state. A single-window session
    has nothing to choose, so the gesture does nothing.
  - Minimized windows and scratchpad windows are hidden from the gesture
    overview by default (so the gesture only offers live workspace windows);
    `minimized on` / `scratchpad on` restore them. When shown, minimized
    windows are dimmed and badged and sit in a compact shelf on the all-desktop
    level, while selecting one restores it. In the tiling layout a minimized
    window leaves the tile grid, so the remaining windows expand.
  - The scratchpad remembers each parked window's size/position, home desktop
    and app class/title (plus browser tab URL when Plasma Browser Integration
    provides it) across script reloads and session restarts, matching restored
    windows by class/title. Shortcuts include numbered toggles for scratchpad
    slots 1–4 in addition to cycle and toggle; an empty slot can run a
    configured launcher command and capture its window. The settings menu
    lists the slots and can close each one.
  - Small windows get extra selection gravity, so they are easier to acquire
    and resist being handed over to a larger neighbour.
  - Windows that are on every desktop (PiP windows included) sit in a
    labelled centre cell at the all-desktop level instead of belonging to one
    desktop's cell (`sharedcenter off` restores the old grouping).
  - Desktop numbers and window title/icon bands are shown by default and can be
    hidden. Padding around the desktop cells and the gap around each window are
    configurable, including `0`.
    Use `folonium-overview-settings` (`numbers`, `titles`, `padding`, `gap`,
    `design`, `layout`, `gesture`, `cursor`, `minimized`, `scratchpad`,
    `show`). The experimental clock/radial layout
    is the default; `layout grid` restores the packed grid. `gesture full` keeps
    all pinch levels and tabs; `gesture single` opens one fixed desktop/monocle
    level only. `cursor off` keeps the pointer in place instead of warping it to
    the selected window. The same settings are on the effect's own page in
    System Settings → Desktop Effects → Folonium Gesture Overview. The clock
    layout grows its cells with the available space, so two desktops or windows
    use nearly half the screen each.
  - The real windows shrink into the overview without a black fade frame, and
    kitty's quick-access panel is hidden while the overview is open.
  - Outside the overview, pinch out to toggle monocle for the window under the
    cursor.
  - The gesture reads raw touchpad movement directly in the compiled effect, with
    ease-in/ease-out animation.


## Why "Folonium"

It is Polonium with one letter moved: Folonium is the fork of
[Polonium](https://github.com/zeroxoneafour/polonium)

Folonium = follow + **नियम** (niyam, Sanskrit for *rule*)
So Polonium but follow the rule

## Credits

This repo is a fork; both halves come from other people's work.

- **[Polonium](https://github.com/zeroxoneafour/polonium)** — the tiling script
  by Vaughan Milliman ([zeroxoneafour](https://github.com/zeroxoneafour)).
  MIT licensed. Everything in `folonium/` builds on it.
- The classic overview in `folonium-overview/` is the scripted Folonium desktop
  grid by mj0x0. The compiled touchpad gesture overview lives in
  `folonium-gesture-overview/`. They use separate effect ids and can be enabled
  together.
