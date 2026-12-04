/*
    Folonium Overview scene.
    SPDX-License-Identifier: MIT

    One gesture:
      pinch in once  -> current desktop's windows, large enough to read
      pinch further  -> every desktop, packed into cells
      move while held -> choose a neighbouring window / desktop
      release         -> focus it and move the pointer to it
*/
import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.kwin as KWinComponents

Item {
    id: root

    readonly property QtObject targetScreen: KWinComponents.SceneView.screen
    readonly property QtObject effect: KWinComponents.SceneView.effect
    readonly property QtObject currentDesktop: KWinComponents.SceneView.currentDesktop
    readonly property string activity: KWinComponents.Workspace.currentActivity

    readonly property real screenX: targetScreen.geometry.x
    readonly property real screenY: targetScreen.geometry.y
    readonly property real screenW: targetScreen.geometry.width
    readonly property real screenH: targetScreen.geometry.height
    readonly property real cx: root.screenW / 2
    readonly property real cy: root.screenH / 2

    readonly property real p: effect.progress
    readonly property real zoom: effect.zoom
    readonly property int level: effect.level
    readonly property bool quick: effect.quickSwitch
    readonly property bool animateLayout: root.p > 0.99
    readonly property color accent: Kirigami.Theme.highlightColor

    function quickLabel(direction) {
        const info = effect.quickNeighbours[direction];
        if (info === undefined) {
            return "";
        }
        const prefixes = {
            "up": "↑ ",
            "down": "↓ ",
            "left": "← ",
            "right": "→ ",
            "up-left": "↖ ",
            "up-right": "↗ ",
            "down-left": "↙ ",
            "down-right": "↘ "
        };
        const desktop = info.desktop > 0 ? "  ·  D" + info.desktop : "";
        return prefixes[direction] + info.title + desktop;
    }

    // Wallpaper and a dark wash for the single-desktop view. In the all-desktop
    // view each desktop cell draws its own wallpaper instead.
    Item {
        anchors.fill: parent
        opacity: root.quick ? root.p : (root.level >= 2 ? 0 : root.p)

        KWinComponents.DesktopBackground {
            anchors.fill: parent
            activity: root.activity
            desktop: root.currentDesktop
            outputName: root.targetScreen.name
        }
        Rectangle {
            anchors.fill: parent
            color: "black"
            opacity: 0.5
        }
    }

    // Desktop cells behind the windows when the user pinches further.
    Repeater {
        model: KWinComponents.VirtualDesktopModel {}

        delegate: Item {
            id: desktopCell
            required property QtObject desktop
            required property int index

            readonly property string desktopId: String(desktop.id)
            readonly property var cell: effect.desktopCells[desktopId]
            readonly property bool current: desktop === root.currentDesktop

            visible: !root.quick && root.level >= 2 && cell !== undefined
            opacity: visible ? root.p : 0
            x: cell !== undefined ? cell[0] : 0
            y: cell !== undefined ? cell[1] : 0
            width: cell !== undefined ? cell[2] : 0
            height: cell !== undefined ? cell[3] : 0
            clip: true

            Behavior on opacity {
                NumberAnimation { duration: 180; easing.type: Easing.InOutCubic }
            }

            KWinComponents.DesktopBackground {
                anchors.fill: parent
                activity: root.activity
                desktop: desktopCell.desktop
                outputName: root.targetScreen.name
            }
            Rectangle {
                anchors.fill: parent
                color: Qt.rgba(0, 0, 0, 0.48)
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                color: "transparent"
                border.width: desktopCell.current ? 2 : 1
                border.color: desktopCell.current ? root.accent : Qt.rgba(1, 1, 1, 0.28)
            }
            Text {
                x: 10
                y: 8
                text: desktopCell.desktop.x11DesktopNumber
                color: "white"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                style: Text.Outline
                styleColor: Qt.rgba(0, 0, 0, 0.6)
            }
        }
    }

    // Windows. At level 1 only the current desktop is in the model; at level 2
    // every desktop is, and the C++ layout maps each window into its cell.
    Repeater {
        model: KWinComponents.WindowFilterModel {
            activity: root.activity
            screenName: root.targetScreen.name
            windowModel: KWinComponents.WindowModel {}
            minimizedWindows: false
            windowType: ~KWinComponents.WindowFilterModel.Dock &
                        ~KWinComponents.WindowFilterModel.Desktop &
                        ~KWinComponents.WindowFilterModel.Notification &
                        ~KWinComponents.WindowFilterModel.CriticalNotification &
                        ~KWinComponents.WindowFilterModel.OnScreenDisplay
        }

        delegate: Item {
            id: tile

            required property QtObject window

            readonly property string id: String(window.internalId)
            readonly property var lr: effect.layout[id]
            readonly property bool selected: effect.selectedId === id
            readonly property int windowDesktop: (window.desktops && window.desktops.length > 0 && window.desktops[0])
                ? window.desktops[0].x11DesktopNumber : 0
            readonly property real lx: (lr !== undefined && lr.length >= 4) ? lr[0] : 0
            readonly property real ly: (lr !== undefined && lr.length >= 4) ? lr[1] : 0
            readonly property real lw: (lr !== undefined && lr.length >= 4) ? lr[2] : 0
            readonly property real lh: (lr !== undefined && lr.length >= 4) ? lr[3] : 1

            readonly property real quickWidth: Math.min(root.screenW * 0.56,
                root.screenH * 0.72 * window.width / Math.max(1, window.height))
            readonly property real quickHeight: quickWidth * window.height / Math.max(1, window.width)

            visible: lr !== undefined && lw > 0 && lh > 0 && (!root.quick || selected)
            x: root.quick && selected
                ? (root.screenW - quickWidth) / 2
                : root.cx + (tile.lx - root.screenX - root.cx) * root.zoom
            y: root.quick && selected
                ? (root.screenH - quickHeight) / 2
                : root.cy + (tile.ly - root.screenY - root.cy) * root.zoom
            width: root.quick && selected ? quickWidth : tile.lw * root.zoom
            height: root.quick && selected ? quickHeight : tile.lh * root.zoom
            opacity: selected ? 1 : (1 - 0.32 * root.p)
            scale: selected ? (1 + 0.03 * root.p) : 1
            transformOrigin: Item.Center

            Behavior on x {
                enabled: root.animateLayout || root.quick
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on y {
                enabled: root.animateLayout || root.quick
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on width {
                enabled: root.animateLayout || root.quick
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on height {
                enabled: root.animateLayout || root.quick
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on opacity {
                NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
            }
            Behavior on scale {
                NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
            }

            // Live thumbnail, cover-cropped instead of squashed when the tile
            // aspect differs from the real window.
            Item {
                anchors.fill: parent
                clip: true

                KWinComponents.WindowThumbnail {
                    readonly property real windowAspect: tile.window.width / Math.max(1, tile.window.height)
                    readonly property real tileAspect: tile.width / Math.max(1, tile.height)
                    width: tileAspect > windowAspect ? tile.width : tile.height * windowAspect
                    height: tileAspect > windowAspect ? tile.width / windowAspect : tile.height
                    x: (tile.width - width) / 2
                    y: (tile.height - height) / 2
                    wId: tile.window.internalId
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: "transparent"
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.14)
                opacity: root.p
            }

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: "transparent"
                border.width: 3
                border.color: root.accent
                opacity: tile.selected ? root.p : 0
                Behavior on opacity {
                    NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                }
            }

            Rectangle {
                readonly property int bandHeight: Math.min(tile.height, 30)
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: bandHeight
                opacity: root.p
                color: Qt.rgba(0, 0, 0, 0.72)

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 6

                    Kirigami.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 16
                        source: tile.window.icon
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(1, parent.width - 22)
                        text: root.quick && tile.windowDesktop > 0
                            ? tile.window.caption + "  ·  D" + tile.windowDesktop
                            : tile.window.caption
                        color: "white"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onClicked: {
                    if (effect.selectedId === tile.id) {
                        effect.activateWindow(tile.id);
                    } else {
                        effect.selectWindow(tile.id);
                    }
                }
            }
        }
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 20
        text: root.quick
            ? i18nd("kwin_effect_foloniumoverview", "Quick switch · release to focus")
            : (root.level >= 2
                ? i18nd("kwin_effect_foloniumoverview", "3-finger swipe to move · pinch out or click to focus")
                : i18nd("kwin_effect_foloniumoverview", "3-finger swipe to move · pinch further for desktops"))
        color: "white"
        opacity: 0.88 * root.p
        font.pixelSize: 14
        style: Text.Outline
        styleColor: Qt.rgba(0, 0, 0, 0.5)
    }

    // Directional intent: the quick card stays single-window, but these chips
    // say exactly which window a swipe in each direction will select.
    Item {
        anchors.fill: parent
        visible: root.quick
        opacity: root.p

        component QuickHint: Rectangle {
            id: hint
            property string text: ""
            property bool compact: false
            visible: text !== ""
            width: Math.min(root.screenW * (hint.compact ? 0.23 : 0.31), label.implicitWidth + 18)
            height: hint.compact ? 25 : 28
            radius: 7
            color: Qt.rgba(0, 0, 0, 0.68)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.18)

            Text {
                id: label
                anchors.centerIn: parent
                width: Math.max(1, hint.width - 18)
                text: hint.text
                color: "white"
                font.pixelSize: hint.compact ? 11 : 12
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
        }

        QuickHint {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 52
            text: root.quickLabel("up")
        }
        QuickHint {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 34
            text: root.quickLabel("down")
        }
        QuickHint {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 24
            text: root.quickLabel("left")
        }
        QuickHint {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            anchors.rightMargin: 24
            text: root.quickLabel("right")
        }
        QuickHint {
            compact: true
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.leftMargin: 30
            anchors.topMargin: 96
            text: root.quickLabel("up-left")
        }
        QuickHint {
            compact: true
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: 30
            anchors.topMargin: 96
            text: root.quickLabel("up-right")
        }
        QuickHint {
            compact: true
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.leftMargin: 30
            anchors.bottomMargin: 78
            text: root.quickLabel("down-left")
        }
        QuickHint {
            compact: true
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 30
            anchors.bottomMargin: 78
            text: root.quickLabel("down-right")
        }
    }

    // This overview is gesture-only. Clicks that reach the background leave
    // the overview; clicks on a window are handled by the tile itself.
    MouseArea {
        z: -1
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => mouse.accepted = true
        onClicked: (mouse) => {
            if (mouse.button === Qt.LeftButton) {
                effect.exitOverview(false);
            }
        }
        onWheel: (wheel) => wheel.accepted = true
    }
}
