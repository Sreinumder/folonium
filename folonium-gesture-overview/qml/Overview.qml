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
    readonly property bool sceneActive: effect.sceneActive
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
    readonly property real cellScale: root.level >= 3 ? root.zoom : 1.0
    readonly property int level: effect.level
    readonly property bool tabMode: effect.tabMode
    readonly property int selectedTab: effect.selectedTab
    readonly property string tabWindowId: effect.tabWindowId
    readonly property int tabWindowWidth: effect.tabWindowWidth
    readonly property int tabWindowHeight: effect.tabWindowHeight
    readonly property string tabAppIcon: effect.tabAppIcon
    readonly property int pad: effect.padding
    readonly property bool showNumbers: effect.showDesktopNumbers
    readonly property bool showTitles: effect.showWindowTitles
    readonly property bool animateLayout: root.p > 0.99
    readonly property color accent: Kirigami.Theme.highlightColor

    readonly property var selectedLayout: effect.layout[effect.selectedId]
    readonly property bool hasSelectedLayout: selectedLayout !== undefined &&
                                               selectedLayout.length >= 4
    readonly property real selectedX: hasSelectedLayout
        ? root.cx + (selectedLayout[0] - root.screenX - root.cx) * root.zoom
        : root.screenW * 0.10
    readonly property real selectedY: hasSelectedLayout
        ? root.cy + (selectedLayout[1] - root.screenY - root.cy) * root.zoom
        : root.screenH * 0.10
    readonly property real selectedW: hasSelectedLayout ? selectedLayout[2] * root.zoom : root.screenW * 0.80
    readonly property real selectedH: hasSelectedLayout ? selectedLayout[3] * root.zoom : root.screenH * 0.80

    readonly property var enterCurve: [0.16, 1, 0.3, 1]
    readonly property var exitCurve: [0.65, 0, 0.35, 1]
    readonly property var layoutCurve: root.level >= 2 ? enterCurve : exitCurve

    // A single dark backdrop under both levels. It keeps the gaps between
    // desktop cells calm and makes the transition into/out of the overview
    // read as one state change.
    Rectangle {
        z: -1
        anchors.fill: parent
        color: "black"
    }

    // Wallpaper and a dark wash for the single-desktop view. In the all-desktop
    // view each desktop cell draws its own wallpaper instead.
    Item {
        anchors.fill: parent
        opacity: root.tabMode ? 0 : (root.level === 1 ? 1 : (root.level === 2 ? 1 - root.p : 0))

        Behavior on opacity {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }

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

    // Desktop cells behind the windows when the user pinches further. A
    // monocle desktop contributes one cell per stacked window.
    Repeater {
        model: KWinComponents.VirtualDesktopModel {}

        delegate: Item {
            id: desktopCell
            required property QtObject desktop

            readonly property string desktopId: String(desktop.id)
            readonly property var cells: effect.desktopCells[desktopId] !== undefined
                                         ? effect.desktopCells[desktopId] : []

            anchors.fill: parent
            visible: cells.length > 0
            opacity: (root.tabMode ? 0 : (root.level === 2 && cells.length > 0) ? root.p : 0)

            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }

            Repeater {
                model: desktopCell.cells

                delegate: Item {
                    required property var modelData

                    x: modelData[0]
                    y: modelData[1]
                    width: modelData[2]
                    height: modelData[3]
                    clip: true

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
                }
            }
        }
    }

    // Activity cells at the deepest zoom.
    Repeater {
        model: effect.activityList

        delegate: Item {
            required property var modelData

            readonly property string activityId: String(modelData.id)
            readonly property var cell: effect.activityCells[activityId]

            visible: cell !== undefined
            opacity: (root.tabMode ? 0 : (root.level >= 3 && cell !== undefined) ? 1 : 0)
            x: cell !== undefined ? root.cx + (cell[0] - root.screenX - root.cx) * root.cellScale : 0
            y: cell !== undefined ? root.cy + (cell[1] - root.screenY - root.cy) * root.cellScale : 0
            width: cell !== undefined ? cell[2] * root.cellScale : 0
            height: cell !== undefined ? cell[3] * root.cellScale : 0
            clip: true

            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on x {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on y {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on width {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on height {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }

            KWinComponents.DesktopBackground {
                anchors.fill: parent
                activity: modelData.id
                desktop: root.currentDesktop
                outputName: root.targetScreen.name
            }
            Rectangle {
                anchors.fill: parent
                color: Qt.rgba(0, 0, 0, 0.48)
            }
        }
    }

    // Nested desktop sub-cells inside each activity cell at level 3.
    Repeater {
        model: effect.activityDesktopList

        delegate: Item {
            id: desktopItem
            required property var modelData

            readonly property bool current: modelData.currentActivity && modelData.currentDesktop

            visible: root.level >= 3 && !root.tabMode
            opacity: root.level >= 3 ? 1 : 0
            x: root.cx + (modelData.x - root.screenX - root.cx) * root.cellScale
            y: root.cy + (modelData.y - root.screenY - root.cy) * root.cellScale
            width: modelData.w * root.cellScale
            height: modelData.h * root.cellScale

            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }

            Rectangle {
                anchors.fill: parent
                color: Qt.rgba(0, 0, 0, 0.30)
                radius: Math.min(6, root.pad)
            }
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                radius: Math.min(6, root.pad)
                border.width: desktopItem.current ? 2 : 1
                border.color: desktopItem.current ? root.accent : Qt.rgba(1, 1, 1, 0.16)
            }
        }
    }

    // Centre cell for windows that are on every desktop. They belong to no
    // single desktop cell, so at level 2 and up they sit in the middle of the
    // ring; the C++ layout puts their thumbnails into this rect.
    Item {
        id: sharedCellBackdrop

        readonly property var cell: effect.sharedCell
        readonly property bool present: cell !== undefined && cell.length >= 4

        visible: present && root.level >= 2 && !root.tabMode
        opacity: root.level >= 2 ? root.p : 0
        x: present ? root.cx + (cell[0] - root.screenX - root.cx) * root.zoom : 0
        y: present ? root.cy + (cell[1] - root.screenY - root.cy) * root.zoom : 0
        width: present ? cell[2] * root.zoom : 0
        height: present ? cell[3] * root.zoom : 0

        Behavior on opacity {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Math.min(10, Math.min(parent.width, parent.height) * 0.06)
            color: Qt.rgba(0, 0, 0, 0.45)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.18)
        }

        Text {
            visible: parent.width >= 120 && parent.height >= 40
            x: 10
            y: 8
            text: qsTr("All desktops")
            color: "white"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            style: Text.Outline
            styleColor: Qt.rgba(0, 0, 0, 0.6)
        }
    }

    // Windows. At level 1 only the current desktop is in the model; at level 2
    // every desktop is, and the C++ layout maps each window into its cell.
    Repeater {
        model: KWinComponents.WindowFilterModel {
            screenName: root.targetScreen.name
            windowModel: KWinComponents.WindowModel {}
            minimizedWindows: true
            windowType: ~KWinComponents.WindowFilterModel.Dock &
                        ~KWinComponents.WindowFilterModel.Desktop &
                        ~KWinComponents.WindowFilterModel.Notification &
                        ~KWinComponents.WindowFilterModel.CriticalNotification &
                        ~KWinComponents.WindowFilterModel.OnScreenDisplay
        }

        delegate: Item {
            id: tile

            required property QtObject window

            property var heldLr

            readonly property string id: String(window.internalId)
            readonly property var lr: effect.layout[id]
            readonly property var startLr: effect.fromLayout[id]
            readonly property bool present: lr !== undefined
            readonly property bool selected: effect.selectedId === id
            readonly property var shownLr: {
                if (lr === undefined) {
                    return heldLr;
                }
                if (startLr !== undefined && startLr.length >= 4 && root.p < 0.999) {
                    const t = root.p;
                    return [
                        startLr[0] + (lr[0] - startLr[0]) * t,
                        startLr[1] + (lr[1] - startLr[1]) * t,
                        startLr[2] + (lr[2] - startLr[2]) * t,
                        startLr[3] + (lr[3] - startLr[3]) * t
                    ];
                }
                return lr;
            }
            readonly property real lx: (shownLr !== undefined && shownLr.length >= 4) ? shownLr[0] : 0
            readonly property real ly: (shownLr !== undefined && shownLr.length >= 4) ? shownLr[1] : 0
            readonly property real lw: (shownLr !== undefined && shownLr.length >= 4) ? shownLr[2] : 0
            readonly property real lh: (shownLr !== undefined && shownLr.length >= 4) ? shownLr[3] : 0

            onLrChanged: {
                if (lr !== undefined) {
                    heldLr = lr;
                }
            }

            visible: shownLr !== undefined && lw > 0 && lh > 0
            x: root.cx + (tile.lx - root.screenX - root.cx) * root.zoom
            y: root.cy + (tile.ly - root.screenY - root.cy) * root.zoom
            width: tile.lw * root.zoom
            height: tile.lh * root.zoom
            opacity: (root.tabMode ? 0 : 1) *
                     (present ? (selected ? 1 : (1 - 0.32 * root.p)) *
                              (startLr !== undefined ? 1 : root.p) : 0) *
                     (tile.window.minimized ? 0.55 : 1)
            scale: selected ? (1 + 0.03 * root.p) : 1
            transformOrigin: Item.Center
            z: selected ? 2 : 1 + Math.min(0.9, window.stackingOrder / 10000)

            Behavior on x {
                enabled: root.sceneActive && root.animateLayout
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on y {
                enabled: root.sceneActive && root.animateLayout
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on width {
                enabled: root.sceneActive && root.animateLayout
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on height {
                enabled: root.sceneActive && root.animateLayout
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
            }
            Behavior on scale {
                enabled: root.sceneActive
                NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
            }

            // Live thumbnail, cover-cropped instead of squashed when the tile
            // aspect differs from the real window.
            Item {
                anchors.fill: parent
                clip: true

                // Minimized windows often have no fresh thumbnail. Show the
                // app icon behind it so the tile never reads as empty.
                Kirigami.Icon {
                    visible: tile.window.minimized
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height) * 0.34
                    height: width
                    source: tile.window.icon
                    opacity: 0.9
                }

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
                radius: Math.min(6, Math.min(tile.width, tile.height) * 0.08)
                color: "transparent"
                border.width: Math.max(1.5, Math.min(3, Math.min(tile.width, tile.height) * 0.02))
                border.color: root.accent
                opacity: tile.selected ? root.p : 0
            }

            Rectangle {
                visible: tile.window.minimized
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 6
                width: 22
                height: 22
                radius: 11
                color: Qt.rgba(0, 0, 0, 0.72)
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.2)
                z: 2

                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: 13
                    height: 13
                    source: "window-minimize"
                    color: "white"
                }
            }

            Rectangle {
                id: windowTitleBand
                visible: root.showTitles && tile.height >= 42 && tile.width >= 80
                readonly property int bandHeight: Math.min(30, Math.max(22, Math.round(tile.height * 0.22)))
                readonly property int iconSize: Math.round(
                    Math.max(28, Math.min(52, Math.min(bandHeight * 1.9, tile.height * 0.62))))
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: bandHeight
                opacity: root.p
                color: Qt.rgba(0, 0, 0, 0.72)

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: windowTitleBand.iconSize + 17
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    text: tile.window.caption
                    color: "white"
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }

                // The window icon is much larger than the title band and is
                // centred on its top edge, so it visibly grows out of the dark
                // background while the title stays readable beside it.
                Item {
                    id: windowIconBadge
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    y: -windowTitleBand.iconSize / 2
                    width: windowTitleBand.iconSize
                    height: windowTitleBand.iconSize
                    z: 1

                    Rectangle {
                        anchors.fill: parent
                        radius: Math.min(15, width * 0.28)
                        color: Qt.rgba(0, 0, 0, 0.55)
                        border.width: 1
                        border.color: Qt.rgba(1, 1, 1, 0.22)
                    }
                    Kirigami.Icon {
                        anchors.fill: parent
                        anchors.margins: 3
                        source: tile.window.icon
                    }
                }
            }
        }
    }

    // Desktop numbers sit above the windows so they stay readable even when a
    // window fills most of its cell. A monocle desktop can have several cells;
    // label only the first one.
    Repeater {
        model: KWinComponents.VirtualDesktopModel {}

        delegate: Item {
            id: desktopNumbers

            required property QtObject desktop

            readonly property string desktopId: String(desktop.id)
            readonly property var cells: effect.desktopCells[desktopId] !== undefined
                                         ? effect.desktopCells[desktopId] : []

            anchors.fill: parent
            visible: root.showNumbers && cells.length > 0
            z: 4

            Repeater {
                model: desktopNumbers.cells

                delegate: Text {
                    required property var modelData
                    required property int index

                    visible: index === 0 && modelData[2] >= 44 && modelData[3] >= 34
                    opacity: root.tabMode ? 0 : (root.level === 2 ? root.p : 0)
                    x: modelData[0] + 10
                    y: modelData[1] + 8
                    z: 4
                    text: desktopNumbers.desktop.x11DesktopNumber
                    color: "white"
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    style: Text.Outline
                    styleColor: Qt.rgba(0, 0, 0, 0.6)
                }
            }
        }
    }

    // Activity names above the activity cells.
    Repeater {
        model: effect.activityList

        delegate: Text {
            required property var modelData

            readonly property var cell: effect.activityCells[String(modelData.id)]

            visible: cell !== undefined && cell[2] >= 80 && cell[3] >= 34
            opacity: root.tabMode ? 0 : (root.level >= 3 ? 1 : 0)
            x: cell !== undefined ? root.cx + (cell[0] - root.screenX - root.cx) * root.cellScale + 12 : 0
            y: cell !== undefined ? root.cy + (cell[1] - root.screenY - root.cy) * root.cellScale + 9 : 0
            z: 4
            text: modelData.name
            color: modelData.current ? root.accent : "white"
            font.pixelSize: 15
            font.weight: Font.DemiBold
            style: Text.Outline
            styleColor: Qt.rgba(0, 0, 0, 0.65)

            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
        }
    }

    // Tab view (state 0). The tab provider fills effect.tabs; the same focus
    // pointer selects a card.
    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: root.tabMode ? 1 : 0
        z: 4.5

        Behavior on opacity {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 180
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
    }

    // Live preview of the selected tab. The tab strip sits above it and the
    // selected tab is switched in the background, so this updates as the focus
    // moves.
    Item {
        id: tabPreview

        // While not in tab mode the preview sits exactly on the selected
        // window, so entering state 0 reads as a translation (or a scale +
        // translation from a desktop cell) instead of a fade from nowhere.
        visible: root.tabMode || opacity > 0.01
        opacity: root.tabMode ? 1 : 0
        z: 4.8
        x: root.tabMode ? root.screenW * 0.10 : root.selectedX
        y: root.tabMode ? root.screenH * 0.10 : root.selectedY
        width: root.tabMode ? root.screenW * 0.80 : root.selectedW
        height: root.tabMode ? root.screenH * 0.80 : root.selectedH
        clip: true

        Behavior on opacity {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 180
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
        Behavior on x {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
        Behavior on y {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
        Behavior on width {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
        Behavior on height {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 240
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }

        KWinComponents.WindowThumbnail {
            readonly property real windowAspect: root.tabWindowWidth / Math.max(1, root.tabWindowHeight)
            readonly property real boxAspect: parent.width / Math.max(1, parent.height)
            // Contain, never crop: the whole window keeps its original ratio.
            width: boxAspect > windowAspect ? parent.height * windowAspect : parent.width
            height: boxAspect > windowAspect ? parent.height : parent.width / windowAspect
            x: (parent.width - width) / 2
            y: (parent.height - height) / 2
            wId: root.tabWindowId
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: root.tabMode ? 0.35 : 0
        z: 4.7

        Behavior on opacity {
            enabled: root.sceneActive
            NumberAnimation {
                duration: 180
                easing.type: Easing.BezierSpline
                easing.bezierCurve: root.layoutCurve
            }
        }
    }

    Repeater {
        model: root.tabMode ? effect.tabs : []

        delegate: Rectangle {
            required property var modelData

            readonly property bool selected: modelData.index === effect.selectedTab
            readonly property bool hasIcon: root.tabAppIcon !== ""
            readonly property string tabIcon: modelData.icon ? String(modelData.icon) : ""

            x: modelData.x - root.screenX
            y: modelData.y - root.screenY
            width: modelData.w
            height: modelData.h
            z: 6
            radius: Math.min(9, height * 0.16)
            color: selected ? Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.92)
                            : Qt.rgba(0, 0, 0, 0.84)
            border.width: selected ? 3 : 1
            border.color: selected ? root.accent : Qt.rgba(1, 1, 1, 0.22)

            Image {
                visible: parent.tabIcon !== ""
                anchors.left: parent.left
                anchors.leftMargin: 11
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 22
                source: parent.tabIcon !== "" ? "file://" + parent.tabIcon : ""
                fillMode: Image.PreserveAspectFit
            }

            Kirigami.Icon {
                visible: parent.tabIcon === "" && parent.hasIcon
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                source: root.tabAppIcon
            }

            Text {
                anchors.fill: parent
                anchors.leftMargin: (parent.tabIcon !== "" || parent.hasIcon) ? 41 : 13
                anchors.rightMargin: 40
                verticalAlignment: Text.AlignVCenter
                text: modelData.title
                color: "white"
                font.pixelSize: 14
                elide: Text.ElideRight
            }

            Kirigami.Icon {
                visible: modelData.media === true
                anchors.right: parent.right
                anchors.rightMargin: parent.selected ? 24 : 10
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                source: "audio-volume-high"
                color: "white"
            }

            Rectangle {
                visible: modelData.active
                width: 7
                height: 7
                radius: 3.5
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                color: root.accent
            }
        }
    }

    // Desktop numbers inside activity cells, above the windows.
    Repeater {
        model: effect.activityDesktopList

        delegate: Text {
            required property var modelData

            visible: root.level >= 3 && !root.tabMode
            opacity: root.level >= 3 ? 1 : 0
            x: root.cx + (modelData.x - root.screenX - root.cx) * root.cellScale + 6
            y: root.cy + (modelData.y - root.screenY - root.cy) * root.cellScale + 4
            z: 4
            text: modelData.number
            color: (modelData.currentActivity && modelData.currentDesktop) ? root.accent : "white"
            font.pixelSize: 12
            font.weight: Font.DemiBold
            style: Text.Outline
            styleColor: Qt.rgba(0, 0, 0, 0.6)

            Behavior on opacity {
                enabled: root.sceneActive
                NumberAnimation {
                    duration: 240
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: root.layoutCurve
                }
            }
        }
    }

    // This overview is gesture-only.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => mouse.accepted = true
        onWheel: (wheel) => wheel.accepted = true
    }
}
