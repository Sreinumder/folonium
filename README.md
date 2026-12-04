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
  - Monocle keeps the normal tiled slots and maximises only the focused window.
    Switching focus grows/shrinks that window instead of re-laying out the
    desktop. Borders are hidden in monocle and on fullscreen windows.
  - Touchpad: a three-finger horizontal swipe moves focus between windows;
    four-finger up/down or three-finger pinch in/out opens the overview with a
    Kiri-style zoom and spring, and closing it focuses the window under the
    pointer.
  - A small compiled border effect draws an accent outline around decorated
    tiled windows. Monocle and fullscreen windows opt out.
  - It uses a saver script that saves all the tiling state of each screen and desktop and remembers it. so the state persists even after logout/shutdown.
- It features an overview desktop effect which integrate well with the script:
  - You can toggle with a shortcut key.
  - enable cursor transpose feature to move your cursor to exactly the place where you clicked on or while you toggle the overview.
  - select with the left click
  - close with middle click
  - additional option with right click
  - drag the windows to another desktop or an empty one with left click drag.
  - clone a window into another desktop with right click drag.
  - features multiple media player controller on top right corner.
    - on left click on the media art. takes you to the desktop and window where the media is playing.
    - it has seekbar, cycleable speed, play/pause, next/previous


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
- **Polonium Overview** (the "better overview" effect) — the desktop overview
  effect by [mj0x0](https://github.com/mj0x0). GPL-2.0-or-later. Everything in
  `folonium-overview/` builds on it.
