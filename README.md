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
    - toggle tiling entirely
    - Define different sets of config like above.
  - Monocle stacks every window on the desktop as a full-screen window, like
    the main branch. The gesture overview gives that stack a traversable slot
    grid, and pinch-out outside the overview toggles monocle for the window
    under the cursor.
  - It uses a saver script that saves all the tiling state of each screen and desktop and remembers it. so the state persists even after logout/shutdown.
- It features a gesture-driven spatial window overview:
  - Pinch three fingers in to zoom the current desktop's windows out. Releasing
    leaves the overview open; pinch further while still holding to show the
    existing desktops that have windows in close cells.
  - Swipe while it is still opening for a single-window quick switch: eight
    direction chips show which window each way will focus, including windows on
    other desktops.
  - In the overview, three-finger swipes move an accelerated virtual focus
    pointer over the raw layout, so horizontal, vertical and diagonal movement
    all select the window in that direction. Vertical swipes step between
    existing desktops at the single-desktop level.
  - Click a window to select it; click it again or pinch out to focus it and
    leave the overview with the pointer moved onto it.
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
- The gesture overview in `folonium-overview/` is written for Folonium and is
  not the old Polonium Overview code.
