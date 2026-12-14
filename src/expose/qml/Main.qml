/*
    SPDX-FileCopyrightText: 2021 Vlad Zahorodnii <vlad.zahorodnii@kde.org>
    SPDX-FileCopyrightText: 2022 ivan tkachenko <me@ratijas.tk>
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import Qt5Compat.GraphicalEffects
import QtQuick.Layouts
import org.kde.kwin as KWinComponents
import org.kde.kwin.private.effects
import org.kde.kirigami as Kirigami
import org.kde.plasma.extras as PlasmaExtras

Item {
    id: container

    readonly property QtObject effect: KWinComponents.SceneView.effect
    readonly property QtObject targetScreen: KWinComponents.SceneView.screen

    property bool animationEnabled: false
    property bool organized: false
    // 0 = desktop as it is, 1 = windows laid out. Follows the fingers during a swipe,
    // and animates to the nearest end once the effect settles.
    property real progress: 0
    // Where the fingers are during a swipe; progress chases it at a capped speed.
    property real fingerTarget: 0
    // A swipe and its release drive a spring: progress has its own velocity, so it never stops dead
    // and a release carries on with the speed the fingers had.
    property real springTarget: 0
    property real velocity: 0
    property real fingerVelocity: 0
    property real lastFinger: 0
    property bool released: false
    // Closing by picking a window (or Esc) overshoots a little, so the chosen window grows just past its
    // size and settles back. A swipe down still lands without a bounce.
    property bool bounceClose: false
    // The search field is built once the swipe ends; building it as the swipe starts stalls KWin.
    property bool searchReady: false

    function follow(factor) {
        progressAnimation.stop();
        fingerTarget = factor;
        bounceClose = false;
        if (!spring.running) {
            lastFinger = factor;
            fingerVelocity = 0;
            velocity = 0;
            released = false;
            spring.start();
        }
    }

    // capped: the speed limit only applies after a swipe; a click, Esc or a shortcut stays fast.
    function settle(capped) {
        const target = organized ? 1 : 0;
        bounceClose = !capped && target === 0;
        if (bounceClose) {
            progressAnimation.stop();
            springTarget = 0;
            released = true;
            if (!spring.running) {
                velocity = 0;
                spring.start();
            }
            return;
        }
        if (capped) {
            // After a swipe the spring settles it, keeping the speed the fingers left it with.
            progressAnimation.stop();
            springTarget = target;
            released = true;
            if (!spring.running) {
                spring.start();
            }
            return;
        }
        spring.stop();
        progressAnimation.stop();
        // OutCubic starts at three times its average speed; stretch it so that peak stays under releaseSpeed.
        let duration = container.effect.animationDuration;
        if (capped && container.effect.releaseSpeed > 0) {
            duration = Math.max(duration, 3000 * Math.abs(target - progress) / container.effect.releaseSpeed);
        }
        progressAnimation.duration = duration;
        progressAnimation.from = progress;
        progressAnimation.to = target;
        progressAnimation.start();
    }

    function start() {
        if (!effect.gestureInProgress) {
            searchReady = true;
        }
        animationEnabled = true;
        organized = true;
        if (effect.gestureInProgress) {
            follow(effect.partialActivationFactor);
        } else {
            settle(false);
        }
    }

    function stop() {
        organized = false;
        settle(effect.gestureInProgress);
    }

    // Spring that follows the fingers (position and speed) during a swipe, then settles on release.
    FrameAnimation {
        id: spring
        onTriggered: {
            const dt = Math.min(frameTime, 0.05);
            if (!container.released) {
                // Smoothed finger speed: feeding it to the spring keeps the view on the fingers without lag.
                const raw = (container.fingerTarget - container.lastFinger) / Math.max(dt, 0.001);
                container.lastFinger = container.fingerTarget;
                container.fingerVelocity += (raw - container.fingerVelocity) * (1 - Math.exp(-dt / 0.03));
                // Past the end the view stretches a little, with resistance, and springs back on release.
                container.springTarget = container.fingerTarget + 0.06 * (1 - Math.exp(-3 * container.effect.overshoot));
            }
            // Tracking: stiff and almost critically damped. Release: softer, with a small bounce.
            const omega = container.bounceClose ? 23 : (container.released ? 26 : 50);
            // Closing is critically damped so it eases into the desktop instead of hitting it.
            const zeta = container.bounceClose ? 0.78 : (!container.released ? 0.95 : (container.springTarget > 0 ? 0.62 : 1.0));
            // At either end the fingers can keep moving but the target can't, so their speed no longer counts.
            const atEnd = container.fingerTarget <= 0 || container.fingerTarget >= 1;
            const targetVelocity = container.released || atEnd ? 0 : container.fingerVelocity;
            const cap = container.effect.maxSpeed > 0 ? container.effect.maxSpeed : 1000;
            let x = container.progress;
            let v = container.velocity;
            const n = Math.ceil(dt / 0.004);
            const h = dt / n;
            for (let i = 0; i < n; i++) {
                const a = omega * omega * (container.springTarget - x) + 2 * zeta * omega * (targetVelocity - v);
                v = Math.max(-cap, Math.min(cap, v + a * h));
                x += v * h;
            }
            if (container.released) {
                // Closing ends at the desktop as it is; going past it would move windows off their places.
                if (container.springTarget === 0 && x <= 0 && !container.bounceClose) {
                    x = 0;
                    v = 0;
                }
            }
            x = Math.max(-0.08, Math.min(1.08, x));
            container.velocity = v;
            container.progress = x;
            // Ends once the rest of the bounce would be invisible: the chosen window takes input only after this.
            if (container.released && Math.abs(container.springTarget - x) < 0.003 && Math.abs(v) < 0.05) {
                container.progress = container.springTarget;
                stop();
                if (!container.organized) {
                    container.effect.closeFinished();
                }
            }
        }
    }

    NumberAnimation {
        id: progressAnimation
        target: container
        property: "progress"
        easing.type: Easing.OutCubic
        onFinished: {
            if (!container.organized) {
                container.effect.closeFinished();
            }
        }
    }

    Connections {
        target: container.effect
        function onPartialActivationFactorChanged() {
            if (container.effect.gestureInProgress) {
                container.follow(container.effect.partialActivationFactor);
            }
        }
        function onGestureInProgressChanged() {
            if (container.effect.gestureInProgress) {
                container.follow(container.effect.partialActivationFactor);
            } else {
                container.searchReady = true;
                container.settle(true);
            }
        }
    }

    Keys.onEscapePressed: effect.deactivate(container.effect.animationDuration);

    Keys.priority: Keys.AfterItem
    Keys.forwardTo: searchLoader.item ? [searchLoader.item] : []
    Keys.onLeftPressed: {
        let view = effect.getView(Qt.LeftEdge)
        if (view) {
            effect.activateView(view)
        }
    }
    Keys.onRightPressed: {
        let view = effect.getView(Qt.RightEdge)
        if (view) {
            effect.activateView(view)
        }
    }
    Keys.onUpPressed: {
        let view = effect.getView(Qt.TopEdge)
        if (view) {
            effect.activateView(view)
        }
    }
    Keys.onDownPressed: {
        let view = effect.getView(Qt.BottomEdge)
        if (view) {
            effect.activateView(view)
        }
    }

    KWinComponents.DesktopBackground {
        activity: KWinComponents.Workspace.currentActivity
        desktop: KWinComponents.Workspace.currentDesktop
        outputName: targetScreen.name
    }

    // Fixed radius so the blur is computed once; animating the radius re-blurs the whole screen every frame.
    KWinComponents.DesktopBackground {
        activity: KWinComponents.Workspace.currentActivity
        desktop: KWinComponents.Workspace.currentDesktop
        outputName: targetScreen.name
        opacity: container.progress
        visible: opacity > 0

        layer.enabled: true
        layer.effect: FastBlur {
            radius: 64
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Kirigami.Theme.backgroundColor
        opacity: 0.75 * container.progress

        TapHandler {
            onTapped: effect.deactivate(container.effect.animationDuration);
        }
    }

    Loader {
        anchors.centerIn: parent
        width: parent.width - (Kirigami.Units.gridUnit * 8)

        active: heap.activeEmpty
        opacity: container.progress

        sourceComponent: PlasmaExtras.PlaceholderMessage {
            iconName: "edit-none"
            text: effect.searchText.length > 0 ? i18nd("kwin", "No Matches") : i18nd("kwin", "No Windows")
        }
    }

    ColumnLayout {
        width: targetScreen.geometry.width
        height: targetScreen.geometry.height
        Loader {
            id: searchLoader
            Layout.alignment: Qt.AlignCenter
            Layout.topMargin: Kirigami.Units.gridUnit
            Layout.preferredWidth: Math.min(parent.width, 20 * Kirigami.Units.gridUnit)
            // Holds the field's height (30 px at the default 18 px grid unit) so the windows don't shift when it appears.
            Layout.preferredHeight: item ? item.implicitHeight : Math.round(Kirigami.Units.gridUnit * 5 / 3)
            active: container.searchReady
            sourceComponent: PlasmaExtras.SearchField {
                focus: false

                // Don't confuse users into thinking it's a full search
                placeholderText: i18nd("kwin", "Filter windows…")

                opacity: container.progress

                // We can't use activeFocus because is not reliable on qml effects
                text: effect.searchText
                // not onTextEdited so that the UI always stays in sync
                onTextChanged: {
                    effect.searchText = text;
                    heap.resetSelected();
                    heap.selectNextItem(WindowHeap.Direction.Down);
                }
                Keys.priority: Keys.AfterItem
                Keys.forwardTo: heap
                Keys.onPressed: {
                    switch (event.key) {
                    case Qt.Key_Down:
                        heap.forceActiveFocus();
                        break;
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                        heap.forceActiveFocus();
                        if (heap.count === 1) {
                            heap.activateIndex(0);
                        }
                        break;
                    default:
                        break;
                    }
                }
                Keys.onEnterPressed: {
                    heap.forceActiveFocus();
                    if (heap.count === 1) {
                        heap.activateCurrentClient();
                    }
                }
            }
        }
        WindowHeap {
            id: heap
            Layout.fillWidth: true
            Layout.fillHeight: true
            focus: true
            padding: Kirigami.Units.gridUnit
            animationDuration: container.effect.animationDuration
            animationEnabled: container.animationEnabled
            organized: container.organized
            showOnly: container.effect.selectedIds
            model: KWinComponents.WindowFilterModel {
                activity: KWinComponents.Workspace.currentActivity
                desktop: KWinComponents.Workspace.currentDesktop
                screenName: targetScreen.name
                windowModel: stackModel
                filter: effect.searchText
                minimizedWindows: !effect.ignoreMinimized
                windowType: ~KWinComponents.WindowFilterModel.Dock &
                            ~KWinComponents.WindowFilterModel.Desktop &
                            ~KWinComponents.WindowFilterModel.Notification &
                            ~KWinComponents.WindowFilterModel.CriticalNotification
            }
            delegate: WindowHeapDelegate {
                id: delegate
                windowHeap: heap
                partialActivationFactor: container.progress
                // Keeps the delegate from running its own animation on top of ours.
                gestureInProgress: !Number.isInteger(container.progress)
                contentItemParent: container
                opacity: 1 - downGestureProgress
                onDownGestureTriggered: window.closeWindow()

                TapHandler {
                    acceptedPointerTypes: PointerDevice.Generic | PointerDevice.Pen
                    acceptedButtons: Qt.MiddleButton
                    // Close on press, so a moving pointer can't turn the click into a cancelled drag.
                    gesturePolicy: TapHandler.WithinBounds
                    onPressedChanged: if (pressed) window.closeWindow();
                }
            }
            onActivated: effect.deactivate(container.effect.animationDuration);
        }
    }

    Instantiator {
        asynchronous: true

        model: KWinComponents.WindowFilterModel {
            desktop: KWinComponents.Workspace.currentDesktop
            screenName: targetScreen.name
            windowModel: stackModel
            windowType: KWinComponents.WindowFilterModel.Dock
        }

        KWinComponents.WindowThumbnail {
            id: windowThumbnail
            wId: model.window.internalId
            x: model.window.x - targetScreen.geometry.x
            y: model.window.y - targetScreen.geometry.y
            z: model.window.stackingOrder
            visible: opacity > 0
            opacity: model.window.hidden ? 0 : 1 - container.progress
        }

        onObjectAdded: (index, object) => {
            object.parent = container
        }
    }

    KWinComponents.WindowModel {
        id: stackModel
    }

    Component.onCompleted: start();
}
