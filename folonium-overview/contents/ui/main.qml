/*
    SPDX-FileCopyrightText: 2026 mj0x0
    SPDX-FileCopyrightText: 2026 Sreinumder
    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.kwin as KWinComponents

KWinComponents.SceneEffect {
    id: effect

    property bool activated: false
    // what KWin actually did: it refuses to start while another full-screen effect runs (e.g. Slide)
    property bool kwinRunning: false
    onActivated: kwinRunning = true
    onDeactivated: {
        kwinRunning = false;
        // During the retry probe KWin deliberately rejects activation while
        // another full-screen effect runs. Keep the requested state so the
        // overview opens at the gesture's progress once KWin accepts it.
        if (retryTimer.running) {
            return;
        }
        // KWin or another full-screen effect ended the scene. Drop any
        // half-finished gesture so the next one starts from a known state.
        progressAnimation.stop();
        gestureActive = false;
        gestureDirection = 0;
        gestureSelects = false;
        selectOnClose = false;
        openProgress = 0;
        activated = false;
        visible = false;
    }
    readonly property int animationDuration: Kirigami.Units.longDuration

    // Continuous scene state: 0 is closed, 1 is the full overview. The pinch
    // handlers write this directly while the fingers move, so the overview
    // follows the touchpad instead of snapping open or shut.
    property real openProgress: 0
    property bool settling: false
    property bool gestureActive: false
    property int gestureDirection: 0
    property real gestureStart: 0
    property real gestureLastValue: 0
    property real gestureLastTime: 0
    property real gestureVelocity: 0
    // A pinch that starts while the overview is already open selects the
    // window under the pointer instead of changing the zoom.
    property bool gestureSelects: false
    // Set when a closing pinch should focus the window the user was pointing
    // at. It is applied at the very end, after the close animation.
    property bool selectOnClose: false

    // KWin's shared QML engine caches files by URL for the whole session; the stamp makes re-enabling the effect load edited files
    property var mainDelegate: Qt.createComponent("ScreenView.qml?" + Date.now())
    delegate: mainDelegate

    // Kiri/niri's overview spring: critically damped and stiff, so a short
    // flick carries into the release instead of easing out like a fixed
    // animation. spring is the stiffness, damping is 2 * sqrt(spring) for a
    // damping ratio of 1.
    SpringAnimation {
        id: progressAnimation
        target: effect
        property: "openProgress"
        spring: 800
        damping: 56.5685
        mass: 1
        epsilon: 0.0001
        onFinished: {
            effect.settling = false;
            if (effect.openProgress <= 0.001) {
                effect.finishClose();
            } else if (effect.openProgress >= 0.999) {
                effect.openProgress = 1;
            }
        }
    }

    Instantiator {
        model: effect.configuration.BorderActivate
        KWinComponents.ScreenEdgeHandler {
            mode: KWinComponents.ScreenEdgeHandler.Pointer
            edge: modelData
            onActivated: effect.toggle()
        }
    }

    Instantiator {
        model: effect.configuration.TouchBorderActivate
        KWinComponents.ScreenEdgeHandler {
            mode: KWinComponents.ScreenEdgeHandler.Touch
            edge: modelData
            onActivated: effect.toggle()
        }
    }

    KWinComponents.ShortcutHandler {
        // The name keys the stored shortcut, so it stays "Better Overview"
        // even though the effect is now Folonium's.
        name: "Better Overview"
        text: i18nd("kwin_effect_foloniumoverview", "Toggle Folonium Overview")
        onActivated: effect.toggle()
    }

    // Three-finger pinch is the overview gesture. KWin reports each direction
    // separately as 0..1 (the first 20% of scale change). Contracting opens
    // (zoom out), expanding closes and selects, and either direction selects
    // the window under the pointer when the overview is already open.
    KWinComponents.PinchGestureHandler {
        direction: KWinComponents.PinchGestureHandler.Direction.Expanding
        fingerCount: 3
        onProgressChanged: effect.pinchProgress(1, progress)
        onActivated: effect.pinchEnd()
        onCancelled: effect.pinchEnd()
    }
    KWinComponents.PinchGestureHandler {
        direction: KWinComponents.PinchGestureHandler.Direction.Contracting
        fingerCount: 3
        onProgressChanged: effect.pinchProgress(-1, progress)
        onActivated: effect.pinchEnd()
        onCancelled: effect.pinchEnd()
    }

    // Kiri's overview gesture as well: four-finger vertical swipe. KWin
    // reports it as 0..1 with velocity from the progress samples, so it uses
    // the same spring as the pinch.
    KWinComponents.SwipeGestureHandler {
        direction: KWinComponents.SwipeGestureHandler.Direction.Up
        fingerCount: 4
        onProgressChanged: effect.pinchProgress(-1, progress)
        onActivated: effect.pinchEnd()
        onCancelled: effect.pinchEnd()
    }
    KWinComponents.SwipeGestureHandler {
        direction: KWinComponents.SwipeGestureHandler.Direction.Down
        fingerCount: 4
        onProgressChanged: effect.pinchProgress(1, progress)
        onActivated: effect.pinchEnd()
        onCancelled: effect.pinchEnd()
    }

    Timer {
        id: retryTimer
        interval: 50
        repeat: true
        property int attempts: 0
        onTriggered: {
            if (++attempts > 20) {
                effect.visible = false;
                effect.openProgress = 0;
                stop();
                return;
            }
            if (effect.activated) {
                stop();
                return;
            }
            effect.beginScene();
        }
    }

    // Start KWin's scene without changing the progress. The gesture keeps
    // accumulating progress while KWin compiles its first frame.
    function beginScene() {
        if (activated) {
            return true;
        }
        progressAnimation.stop();
        visible = true;
        if (!kwinRunning) {
            // start the retry first: the deactivated handler checks it to tell
            // this probe apart from a real end of the scene
            if (!retryTimer.running) {
                retryTimer.attempts = 0;
                retryTimer.start();
            }
            visible = false;
            return false;
        }
        retryTimer.stop();
        activated = true;
        return true;
    }

    function animateTo(target, velocity) {
        progressAnimation.stop();
        if (target >= 1 && !activated) {
            beginScene();
        }
        if (!activated) {
            if (target >= 1) {
                // KWin has not started the scene yet (another full-screen
                // effect is running). Keep the requested state; the retry
                // timer starts it with this progress already applied.
                openProgress = 1;
                return;
            }
            openProgress = 0;
            visible = false;
            return;
        }
        if (Math.abs(target - openProgress) < 0.0001) {
            if (target <= 0.0001) {
                finishClose();
            } else {
                openProgress = 1;
            }
            return;
        }
        settling = true;
        progressAnimation.to = target;
        // QML expresses spring velocity per second; the pinch tracker works in
        // progress per millisecond.
        progressAnimation.velocity = Math.max(-80, Math.min(80, (velocity || 0) * 1000));
        progressAnimation.start();
    }

    function pinchProgress(direction, value) {
        const p = Math.max(0, Math.min(1, Number(value) || 0));
        if (!gestureActive) {
            // Expanding does nothing while the overview is closed.
            if (direction > 0 && openProgress <= 0.001) {
                return;
            }
            // A new pinch takes over from a running open/close animation.
            progressAnimation.stop();
            settling = false;
            // Pinching while the overview is fully open selects the window
            // under the pointer instead of changing the zoom.
            gestureSelects = openProgress >= 0.99;
            gestureActive = true;
            gestureDirection = direction;
            gestureStart = openProgress;
            gestureLastValue = openProgress;
            gestureLastTime = Date.now();
            gestureVelocity = 0;
            if (!activated && !beginScene()) {
                // Keep going; the progress is painted as soon as KWin starts.
            }
        }
        if (gestureSelects) {
            return;
        }
        const next = direction < 0
            ? gestureStart + (1 - gestureStart) * p
            : gestureStart * (1 - p);
        const now = Date.now();
        const dt = now - gestureLastTime;
        if (dt > 0 && dt < 80) {
            // px of scene movement per ms; used to project the release.
            gestureVelocity = (next - gestureLastValue) / dt;
        } else {
            gestureVelocity = 0;
        }
        gestureLastValue = next;
        gestureLastTime = now;
        openProgress = Math.max(0, Math.min(1, next));
    }

    function pinchEnd() {
        if (!gestureActive) {
            return;
        }
        const wasSelect = gestureSelects;
        const value = openProgress;
        const velocity = gestureVelocity;
        gestureActive = false;
        gestureDirection = 0;
        gestureSelects = false;
        // A selection pinch always closes into the window under the pointer.
        if (wasSelect) {
            selectOnClose = true;
            animateTo(0, velocity);
            return;
        }
        // Project the release the way Kiri does: a short flick keeps moving in
        // the same direction, a slow release snaps to the nearer end.
        const projected = value + velocity * 140;
        const target = projected > 0.5 ? 1 : 0;
        if (target === 0) {
            // Only select when the user really meant to close, not on an
            // accidental small pinch.
            selectOnClose = value > 0.25;
            animateTo(0, velocity);
        } else {
            selectOnClose = false;
            animateTo(1, velocity);
        }
    }

    function activeScreenView() {
        return effect.activeView ? effect.activeView.rootItem : null;
    }

    function finishClose() {
        // Select first, while the overview views still exist and still know
        // where the pointer is.
        if (selectOnClose) {
            selectOnClose = false;
            const view = activeScreenView();
            if (view && typeof view.selectForPinch === "function") {
                view.selectForPinch();
            }
        }
        openProgress = 0;
        if (activated) {
            activated = false;
        }
        visible = false;
    }

    function activate() {
        if (activated) {
            animateTo(1, 0);
            return;
        }
        beginScene();
        animateTo(1, 0);
    }

    function deactivate() {
        if (!activated && openProgress <= 0.001) {
            openProgress = 0;
            visible = false;
            return;
        }
        selectOnClose = false;
        animateTo(0, 0);
    }

    function toggle() {
        if (activated || openProgress > 0.001) {
            deactivate();
        } else {
            activate();
        }
    }
}
