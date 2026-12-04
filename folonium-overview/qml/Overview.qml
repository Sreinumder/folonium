/*
    Folonium Overview scene.
    SPDX-License-Identifier: MIT

    One gesture:
      pinch in once  -> current desktop's windows, large enough to read
      pinch further  -> every populated desktop, packed into cells
      relax pinch    -> zoom into the desktop under the focus pointer
      release        -> focus the selected window and move the pointer to it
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
    readonly property bool animateLayout: root.p > 0.99
    readonly property color accent: Kirigami.Theme.highlightColor

    // Wallpaper and a dark wash for the single-desktop view. In the all-desktop
    // view each desktop cell draws its own wallpaper instead.
    Item {
        anchors.fill: parent
        opacity: root.level >= 2 ? 0 : root.p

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

            visible: root.level >= 2 && cell !== undefined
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
            readonly property real lx: (lr !== undefined && lr.length >= 4) ? lr[0] : 0
            readonly property real ly: (lr !== undefined && lr.length >= 4) ? lr[1] : 0
            readonly property real lw: (lr !== undefined && lr.length >= 4) ? lr[2] : 0
            readonly property real lh: (lr !== undefined && lr.length >= 4) ? lr[3] : 1

            visible: lr !== undefined && lw > 0 && lh > 0
            x: root.cx + (tile.lx - root.screenX - root.cx) * root.zoom
            y: root.cy + (tile.ly - root.screenY - root.cy) * root.zoom
            width: tile.lw * root.zoom
            height: tile.lh * root.zoom
            opacity: selected ? 1 : (1 - 0.32 * root.p)
            scale: selected ? (1 + 0.03 * root.p) : 1
            transformOrigin: Item.Center

            Behavior on x {
                enabled: root.animateLayout
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on y {
                enabled: root.animateLayout
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on width {
                enabled: root.animateLayout
                NumberAnimation { duration: 220; easing.type: Easing.InOutCubic }
            }
            Behavior on height {
                enabled: root.animateLayout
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
                        text: tile.window.caption
                        color: "white"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 20
        text: root.level >= 2
            ? i18nd("kwin_effect_foloniumoverview", "Choose a desktop · relax the pinch to zoom in · release to focus")
            : i18nd("kwin_effect_foloniumoverview", "Choose a window · pinch further for desktops · release to focus")
        color: "white"
        opacity: 0.88 * root.p
        font.pixelSize: 14
        style: Text.Outline
        styleColor: Qt.rgba(0, 0, 0, 0.5)
    }

    // This overview is gesture-only.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => mouse.accepted = true
        onWheel: (wheel) => wheel.accepted = true
    }
}
