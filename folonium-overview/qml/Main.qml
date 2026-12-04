/*
    Folonium Overview scene.
    SPDX-License-Identifier: MIT

    One gesture only: pinch three fingers in, keep them down and move to choose
    a neighbouring window, then release. The C++ effect owns the gesture,
    selection and the ease-in/out progress; this scene draws the structure.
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
    readonly property color accent: Kirigami.Theme.highlightColor

    // Wallpaper and a dark wash: both fade in with the gesture, so the first
    // frame is still the real desktop.
    Item {
        anchors.fill: parent
        opacity: root.p

        KWinComponents.DesktopBackground {
            anchors.fill: parent
            activity: root.activity
            desktop: root.currentDesktop
            outputName: root.targetScreen.name
        }
        Rectangle {
            anchors.fill: parent
            color: "black"
            opacity: 0.55
        }
    }

    // Every window on this desktop. The C++ effect supplies its layout rect:
    // a maximized monocle window uses its restore geometry, so the structure
    // is correct even before anything is retiled.
    Repeater {
        model: KWinComponents.WindowFilterModel {
            activity: root.activity
            desktop: root.currentDesktop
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
            opacity: selected ? 1 : (1 - 0.35 * root.p)
            scale: selected ? (1 + 0.035 * root.p) : 1
            transformOrigin: Item.Center

            Behavior on opacity {
                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
            }
            Behavior on scale {
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }

            // Cover-cropped live thumbnail: normal tiles match their real
            // aspect, a maximized monocle tile is cropped instead of squashed.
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
                border.color: Qt.rgba(1, 1, 1, 0.13)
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

            // A compact title band makes the window identifiable even when its
            // live preview is cropped.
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
        text: i18nd("kwin_effect_foloniumoverview", "Move to choose · release to focus")
        color: "white"
        opacity: 0.85 * root.p
        font.pixelSize: 14
        style: Text.Outline
        styleColor: Qt.rgba(0, 0, 0, 0.5)
    }

    // No mouse input: this overview exists for the pinch gesture only.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => mouse.accepted = true
        onWheel: (wheel) => wheel.accepted = true
    }
}
