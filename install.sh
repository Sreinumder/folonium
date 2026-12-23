#!/usr/bin/env bash
# Install or uninstall the three pieces of this repo:
#   - the Folonium KWin tiling script
#   - the Folonium overview KWin effect
#   - the folonium-saver D-Bus service (settings, media, pointer warps)
#
# Usage: ./install.sh [install|uninstall]

set -euo pipefail

REPO=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
DATA=${XDG_DATA_HOME:-$HOME/.local/share}
CONFIG=${XDG_CONFIG_HOME:-$HOME/.config}

SCRIPT_DIR=$DATA/kwin/scripts/folonium
SCRIPTED_EFFECT_DIR=$DATA/kwin/effects/foloniumoverview
GESTURE_BUILD_DIR=${XDG_CACHE_HOME:-$HOME/.cache}/folonium/gesture-overview-build
SAVER_DIR=$DATA/folonium-saver
SERVICE_FILE=$DATA/dbus-1/services/xyz.vaughanm.folonium.service
SETTINGS_APP=$DATA/applications/folonium-settings.desktop
LOCAL_PREFIX=${DATA%/share}
BIN_DIR=$LOCAL_PREFIX/bin
PLUGIN_DIR=$LOCAL_PREFIX/lib/qt6/plugins

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

qdbus_cmd() {
    if command -v qdbus6 >/dev/null 2>&1; then
        qdbus6 "$@"
    elif command -v qdbus >/dev/null 2>&1; then
        qdbus "$@"
    else
        return 1
    fi
}

kwin_running() {
    qdbus_cmd org.kde.KWin /KWin >/dev/null 2>&1
}

set_plugin() {
    local key=$1 value=$2
    if command -v kwriteconfig6 >/dev/null 2>&1; then
        kwriteconfig6 --file kwinrc --group Plugins --key "$key" "$value"
    elif command -v kwriteconfig5 >/dev/null 2>&1; then
        kwriteconfig5 --file kwinrc --group Plugins --key "$key" "$value"
    else
        die "kwriteconfig6/kwriteconfig5 not found"
    fi
}

check_sources() {
    local f
    for f in \
        "$REPO/folonium/src/index.ts" \
        "$REPO/folonium/res/main.js" \
        "$REPO/folonium/res/main.xml" \
        "$REPO/folonium/res/config.ui" \
        "$REPO/folonium/res/metadata.json" \
        "$REPO/folonium-overview/metadata.json" \
        "$REPO/folonium-overview/contents/config/main.xml" \
        "$REPO/folonium-overview/contents/ui/main.qml" \
        "$REPO/folonium-overview/contents/ui/ScreenView.qml" \
        "$REPO/folonium-overview/contents/ui/config.ui" \
        "$REPO/folonium-gesture-overview/CMakeLists.txt" \
        "$REPO/folonium-gesture-overview/metadata.json" \
        "$REPO/folonium-gesture-overview/OverviewEffect.h" \
        "$REPO/folonium-gesture-overview/OverviewEffect.cpp" \
        "$REPO/folonium-gesture-overview/main.cpp" \
        "$REPO/folonium-gesture-overview/config/kcm_foloniumgestureoverview.cpp" \
        "$REPO/folonium-gesture-overview/config/kcm_foloniumgestureoverview.json" \
        "$REPO/folonium-gesture-overview/overview-settings" \
        "$REPO/folonium-gesture-overview/folonium-tabs" \
        "$REPO/folonium-gesture-overview/qml/Overview.qml" \
        "$REPO/folonium-saver/folonium_saver.py"; do
        [ -f "$f" ] || die "missing $f"
    done
}

install_script() {
    local version
    version=$(sed -n 's/^VERSION[[:space:]]*=[[:space:]]*\([^[:space:]]*\).*/\1/p' "$REPO/folonium/Makefile" | head -n1)
    version=${version:-0.0.0}

    say "Installing tiling script to $SCRIPT_DIR"
    rm -rf -- "$SCRIPT_DIR"
    install -d -- "$SCRIPT_DIR/contents/code" "$SCRIPT_DIR/contents/config" "$SCRIPT_DIR/contents/ui"
    install -m 644 -- "$REPO/folonium/src/index.ts" "$SCRIPT_DIR/contents/code/main.mjs"
    install -m 644 -- "$REPO/folonium/res/main.js" "$SCRIPT_DIR/contents/code/main.js"
    install -m 644 -- "$REPO/folonium/src/qml/"*.qml "$SCRIPT_DIR/contents/ui/"
    install -m 644 -- "$REPO/folonium/res/config.ui" "$SCRIPT_DIR/contents/ui/config.ui"
    install -m 644 -- "$REPO/folonium/res/main.xml" "$SCRIPT_DIR/contents/config/main.xml"
    sed -e "s/%VERSION%/$version/g" -e "s/%NAME%/folonium/g" \
        "$REPO/folonium/res/metadata.json" > "$SCRIPT_DIR/metadata.json"
}

install_settings_app() {
    say "Installing settings launcher to $SETTINGS_APP"
    install -d -- "$(dirname -- "$SETTINGS_APP")"
    install -m 644 -- "$REPO/folonium/res/folonium-settings.desktop" "$SETTINGS_APP"
}

install_overview_settings() {
    say "Installing gesture overview settings helper to $BIN_DIR/folonium-overview-settings"
    install -d -- "$BIN_DIR"
    install -m 755 -- "$REPO/folonium-gesture-overview/overview-settings" "$BIN_DIR/folonium-overview-settings"
    install -m 755 -- "$REPO/folonium-gesture-overview/overview-settings" "$BIN_DIR/folonium-gesture-settings"
    install -m 755 -- "$REPO/folonium-gesture-overview/folonium-tabs" "$BIN_DIR/folonium-tabs"
}

install_scripted_overview() {
    say "Installing the classic overview effect to $SCRIPTED_EFFECT_DIR"
    rm -rf -- "$SCRIPTED_EFFECT_DIR"
    install -d -- "$SCRIPTED_EFFECT_DIR/contents/config" "$SCRIPTED_EFFECT_DIR/contents/ui"
    install -m 644 -- "$REPO/folonium-overview/metadata.json" "$SCRIPTED_EFFECT_DIR/metadata.json"
    install -m 644 -- "$REPO/folonium-overview/contents/config/main.xml" \
        "$SCRIPTED_EFFECT_DIR/contents/config/main.xml"
    install -m 644 -- "$REPO/folonium-overview/contents/ui/"*.qml \
        "$SCRIPTED_EFFECT_DIR/contents/ui/"
    install -m 644 -- "$REPO/folonium-overview/contents/ui/config.ui" \
        "$SCRIPTED_EFFECT_DIR/contents/ui/config.ui"
}

install_saver() {
    local python
    python=$(command -v python3) || die "python3 not found"
    say "Installing saver to $SAVER_DIR"
    rm -rf -- "$SAVER_DIR"
    install -d -- "$SAVER_DIR"
    install -m 644 -- "$REPO/folonium-saver/folonium_saver.py" "$SAVER_DIR/folonium_saver.py"

    say "Writing D-Bus service $SERVICE_FILE"
    install -d -- "$(dirname -- "$SERVICE_FILE")"
    cat > "$SERVICE_FILE" <<EOF
[D-BUS Service]
Name=xyz.vaughanm.folonium
Exec="$python" "$SAVER_DIR/folonium_saver.py"
EOF
}

restart_saver() {
    # Keep the scratchpad stack across the upgrade: read it from the running
    # saver before replacing the process, then hand it to the new one.
    local scratch=""
    scratch=$(qdbus_cmd xyz.vaughanm.folonium /saver \
        xyz.vaughanm.folonium.GetScratchpad 2>/dev/null || true)
    pkill -f -- "$SAVER_DIR/folonium_saver.py" >/dev/null 2>&1 || true
    sleep 0.2
    if [ -n "$scratch" ]; then
        qdbus_cmd xyz.vaughanm.folonium /saver \
            xyz.vaughanm.folonium.SetScratchpad "$scratch" >/dev/null 2>&1 || true
    fi
    qdbus_cmd xyz.vaughanm.folonium /saver xyz.vaughanm.folonium.Ping >/dev/null 2>&1 || true
}

reload_kwin() {
    if ! kwin_running; then
        say "KWin is not running; the script and effect load at the next start."
        return
    fi
    say "Reloading KWin script and effect"
    qdbus_cmd org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript folonium >/dev/null 2>&1 || true
    # KWin's QML engine keeps components and imported modules cached by URL, so
    # unloading and reloading the same path would keep running the old code.
    # Load a fresh copy from a new path instead; the canonical package path is
    # what KWin uses at the next login, when there is no cache to worry about.
    local load_root=${XDG_RUNTIME_DIR:-/tmp}
    rm -rf -- "$load_root"/folonium-load.* 2>/dev/null || true
    local load_dir
    load_dir=$(mktemp -d "$load_root/folonium-load.XXXXXX")
    cp -a -- "$SCRIPT_DIR/contents" "$load_dir/contents"
    qdbus_cmd org.kde.KWin /Scripting org.kde.kwin.Scripting.loadDeclarativeScript \
        "$load_dir/contents/ui/main.qml" folonium >/dev/null 2>&1 || true
    # A declarative script only runs after start(); without it the script is
    # loaded but never initializes (no states, no tiling).
    qdbus_cmd org.kde.KWin /Scripting org.kde.kwin.Scripting.start >/dev/null 2>&1 || true
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect foloniumoverview >/dev/null 2>&1 || true
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect foloniumoverview >/dev/null 2>&1 || true
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect foloniumgestureoverview >/dev/null 2>&1 || true
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect foloniumgestureoverview >/dev/null 2>&1 || true
    # The Plasma overview also reacts to touchpad swipes. kiri-mode plasma can
    # bring it back, so make sure it is not the effect holding the gesture.
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect overview >/dev/null 2>&1 || true
    # InputActions is the user's manual gesture layer. Kiri's mode switch may
    # unload it; bring it back so the two gesture sets coexist.
    qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect kwin_gestures >/dev/null 2>&1 || true
}

# The rename from Polonium keeps user data: move the old kwinrc groups over
# byte-for-byte and copy the settings store, so layouts and options survive.
# Renaming the group header in place is what keeps escaped layout text intact;
# reading values back and rewriting them would escape the escapes.
migrate_from_polonium() {
    local old_cfg=$HOME/.config/polonium
    local new_cfg=$HOME/.config/folonium

    if [ ! -e "$new_cfg/settings.json" ] && [ -e "$old_cfg/settings.json" ]; then
        say "Migrating Polonium settings to Folonium"
        install -d -- "$new_cfg"
        cp -p -- "$old_cfg/settings.json" "$new_cfg/settings.json"
    fi

    command -v python3 >/dev/null 2>&1 || return 0
    python3 - "$HOME/.config/kwinrc" <<'PYEOF' || true
import os, sys

path = sys.argv[1]
if not os.path.exists(path):
    raise SystemExit(0)

moves = {
    "[Script-polonium]": "[Script-folonium]",
    "[Effect-betteroverview]": "[Effect-foloniumoverview]",
}

with open(path, encoding="utf-8") as fh:
    lines = fh.read().splitlines(keepends=True)

present = {line.strip() for line in lines if line.startswith("[")}
changed = False
out = []
for line in lines:
    key = line.strip()
    if key in moves and moves[key] not in present:
        out.append(line.replace(key, moves[key], 1))
        changed = True
    else:
        out.append(line)

if changed:
    with open(path, "w", encoding="utf-8") as fh:
        fh.writelines(out)
    print("  moved old kwinrc groups to the folonium names")
PYEOF
}

migrate_gesture_settings() {
    # The compiled gesture overview now has its own effect id, so its settings
    # no longer share the scripted overview's kwinrc group. Copy only the keys
    # this effect owns and leave the classic overview's keys alone.
    command -v kreadconfig6 >/dev/null 2>&1 || return 0
    command -v kwriteconfig6 >/dev/null 2>&1 || return 0
    local key existing value
    for key in ShowDesktopNumbers ShowWindowTitles Padding WindowGap Layout GestureMode; do
        existing=$(kreadconfig6 --file kwinrc \
            --group Effect-foloniumgestureoverview --key "$key" --default "")
        if [ -n "$existing" ]; then
            continue
        fi
        value=$(kreadconfig6 --file kwinrc \
            --group Effect-foloniumoverview --key "$key" --default "")
        if [ -n "$value" ]; then
            kwriteconfig6 --file kwinrc \
                --group Effect-foloniumgestureoverview --key "$key" "$value"
        fi
    done
}

clear_folonium_cache() {
    # Clear folonium saver cache/state only; keep settings.json and kwinrc.
    rm -rf -- "$HOME/.cache/folonium" "$HOME/.cache/folonium-saver" "$HOME/.cache/folonium-saver-state" 2>/dev/null || true
    # KWin caches compiled QML by URL. Clear it so a rebuilt effect cannot load
    # an old scene even when the resource path is unchanged.
    rm -rf -- "${XDG_CACHE_HOME:-$HOME/.cache}/kwin/qmlcache" 2>/dev/null || true
    rm -rf -- "$HOME/.local/share/folonium-saver/cache" "$HOME/.local/share/folonium/cache" 2>/dev/null || true
    # Remove any stray cache files under ~/.config/folonium but keep settings.json
    if [ -d "$HOME/.config/folonium" ]; then
        find "$HOME/.config/folonium" -mindepth 1 -maxdepth 1 ! -name settings.json -exec rm -rf -- {} + 2>/dev/null || true
    fi
    if [ -d "$HOME/.config/folonium-saver" ]; then
        find "$HOME/.config/folonium-saver" -mindepth 1 -maxdepth 1 ! -name settings.json -exec rm -rf -- {} + 2>/dev/null || true
    fi
}

enable_tab_accessibility() {
    # State 0 reads tabs through AT-SPI. Turn the bus on at startup and, when
    # Helium is installed, add the flag its wrapper reads on the next launch.
    if command -v busctl >/dev/null 2>&1; then
        busctl --user set-property org.a11y.Bus /org/a11y/bus \
            org.a11y.Status IsEnabled b true >/dev/null 2>&1 || true
    fi
    if [ -x /opt/helium-browser-bin/helium ]; then
        local flags=$CONFIG/helium-browser-flags.conf
        install -d -- "$(dirname -- "$flags")"
        touch "$flags"
        if ! grep -qxF -- '--force-renderer-accessibility' "$flags"; then
            printf '%s\n' '# Folonium overview tab provider' '--force-renderer-accessibility' >> "$flags"
        fi
    fi
}

build_overview_effect() {
    local src=$REPO/folonium-gesture-overview
    if [ ! -d "$src" ]; then
        die "missing $src"
    fi
    command -v cmake >/dev/null 2>&1 || die "cmake is required to build the overview effect"
    if ! pkg-config --exists epoxy 2>/dev/null; then
        die "epoxy development files are required to build the overview effect"
    fi
    say "Building the Folonium overview effect"
    rm -rf -- "$GESTURE_BUILD_DIR"
    mkdir -p "$GESTURE_BUILD_DIR/fake-vulkan/include/vulkan"
    cat > "$GESTURE_BUILD_DIR/fake-vulkan/include/vulkan/vulkan.h" <<'VKEOF'
#pragma once
#define VK_API_VERSION_1_0 0
#define VK_HEADER_VERSION 363
VKEOF
    local vulkan_lib=""
    local candidate
    for candidate in /usr/lib/libvulkan.so /usr/lib64/libvulkan.so /usr/lib/*/libvulkan.so; do
        if [ -e "$candidate" ]; then
            vulkan_lib=$candidate
            break
        fi
    done
    local args=(
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX="$LOCAL_PREFIX"
        -DKDE_INSTALL_QTPLUGINDIR="$PLUGIN_DIR"
        -DVulkan_INCLUDE_DIR="$GESTURE_BUILD_DIR/fake-vulkan/include"
        -DVulkan_VERSION=1.4.0
    )
    if [ -n "$vulkan_lib" ]; then
        args+=(-DVulkan_LIBRARY="$vulkan_lib")
    fi
    if ! cmake -S "$src" -B "$GESTURE_BUILD_DIR" "${args[@]}" >"$GESTURE_BUILD_DIR/configure.log" 2>&1; then
        die "overview effect configure failed; see $GESTURE_BUILD_DIR/configure.log"
    fi
    if ! cmake --build "$GESTURE_BUILD_DIR" -j"$(nproc)" >"$GESTURE_BUILD_DIR/build.log" 2>&1; then
        die "overview effect build failed; see $GESTURE_BUILD_DIR/build.log"
    fi
    if ! cmake --install "$GESTURE_BUILD_DIR" >"$GESTURE_BUILD_DIR/install.log" 2>&1; then
        die "overview effect install failed; see $GESTURE_BUILD_DIR/install.log"
    fi
    # KWin only looks in Qt's plugin paths. Make this one visible at login.
    install -d -- "$CONFIG/environment.d" "$CONFIG/plasma-workspace/env"
    printf 'QT_PLUGIN_PATH=%s\n' "$PLUGIN_DIR" >"$CONFIG/environment.d/folonium.conf"
    cat > "$CONFIG/plasma-workspace/env/folonium.sh" <<EOF
case ":\${QT_PLUGIN_PATH:-}:" in
    *":$PLUGIN_DIR:"*) ;;
    *) export QT_PLUGIN_PATH="$PLUGIN_DIR\${QT_PLUGIN_PATH:+:\$QT_PLUGIN_PATH}" ;;
esac
EOF
}

install_all() {
    check_sources
    migrate_from_polonium
    migrate_gesture_settings
    install_script
    install_settings_app
    install_overview_settings
    install_scripted_overview
    enable_tab_accessibility
    build_overview_effect
    # The old gesture effect used the classid effect id; remove its binary so
    # KWin only sees the scripted classic overview under foloniumoverview.
    rm -f -- "$PLUGIN_DIR/kwin/effects/plugins/foloniumoverview.so"
    clear_folonium_cache
    install_saver
    set_plugin foloniumEnabled true
    set_plugin foloniumoverviewEnabled true
    set_plugin foloniumgestureoverviewEnabled true
    # Folonium owns the three-finger gestures. Kiri registers the same swipe
    # handlers and switches its own effects in, and Plasma's overview uses a
    # four-finger swipe, so leave Kiri mode and keep Plasma's overview out of
    # the way while Folonium is the tiling window manager.
    if command -v kiri-mode >/dev/null 2>&1; then
        say "Switching Kiri back to Plasma mode"
        kiri-mode plasma --no-osd >/dev/null 2>&1 || true
    fi
    set_plugin overviewEnabled false
    set_plugin overview-during-desktop-switchEnabled false
    # The InputActions KWin effect's plugin id is kwin_gestures, not
    # inputactions. Without this key KWin drops it at login and the 5-finger
    # tap/shortcut gestures stop working.
    set_plugin kwin_gesturesEnabled true
    set_plugin inputactionsEnabled true
    # Monocle is a maximise/unmaximise of the focused tile. KWin's maximize
    # effect is what makes toggling monocle and moving focus read as motion
    # rather than a jump.
    set_plugin maximizeEnabled true
    if command -v kwriteconfig6 >/dev/null 2>&1; then
        kwriteconfig6 --file kwinrc --group Script-folonium --key UseDBusSaver true --type bool
    elif command -v kwriteconfig5 >/dev/null 2>&1; then
        kwriteconfig5 --file kwinrc --group Script-folonium --key UseDBusSaver true --type bool
    fi
    restart_saver
    reload_kwin
    say "Done. Pinch in to zoom out, move to choose, relax the pinch to zoom into a desktop, release to focus."
    say "Log out and back in once: KWin loads the compiled gesture overview plugin and its plugin path at login."
}

uninstall_all() {
    say "Disabling Folonium and both overviews in kwinrc"
    set_plugin foloniumEnabled false
    set_plugin foloniumoverviewEnabled false
    set_plugin foloniumgestureoverviewEnabled false

    if kwin_running; then
        say "Unloading KWin script and effects"
        qdbus_cmd org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript folonium >/dev/null 2>&1 || true
        qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect foloniumoverview >/dev/null 2>&1 || true
        qdbus_cmd org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect foloniumgestureoverview >/dev/null 2>&1 || true
    fi

    say "Stopping saver"
    pkill -f -- "$SAVER_DIR/folonium_saver.py" >/dev/null 2>&1 || true

    say "Removing installed files"
    rm -rf -- "$SCRIPT_DIR" "$SCRIPTED_EFFECT_DIR" "$SAVER_DIR"
    rm -rf -- "${XDG_RUNTIME_DIR:-/tmp}"/folonium-load.* 2>/dev/null || true
    rm -f -- "$SERVICE_FILE" "$SETTINGS_APP"
    rm -f -- "$BIN_DIR/folonium-overview-settings" "$BIN_DIR/folonium-gesture-settings" "$BIN_DIR/folonium-tabs"
    rm -f -- "$PLUGIN_DIR/kwin/effects/plugins/foloniumoverview.so"
    rm -f -- "$PLUGIN_DIR/kwin/effects/plugins/foloniumgestureoverview.so"
    rm -f -- "$PLUGIN_DIR/kwin/effects/configs/kcm_foloniumgestureoverview.so"
    rm -f -- "$CONFIG/environment.d/folonium.conf" "$CONFIG/plasma-workspace/env/folonium.sh"

    clear_folonium_cache
    say "Done. Your settings in ~/.config/folonium/settings.json and kwinrc were kept."
}

case ${1:-install} in
    install) install_all ;;
    uninstall|remove) uninstall_all ;;
    -h|--help|help)
        say "Usage: $0 [install|uninstall]"
        say "  install    copy and enable the tiling script, both overviews and the saver"
        say "  uninstall  disable and remove them, keeping your settings"
        ;;
    *) die "unknown action '$1' (use install or uninstall)" ;;
esac
