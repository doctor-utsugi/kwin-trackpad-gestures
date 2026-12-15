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

    function follow(factor) {
        progressAnimation.stop();
        fingerTarget = Math.max(0, Math.min(1, factor));
        if (effect.maxSpeed > 0) {
            if (!fingerFollow.running) {
                fingerFollow.start();
            }
        } else {
            progress = fingerTarget;
        }
    }

    // capped: after a swipe; a click, Esc or a shortcut. Both ease out along a sine.
    function settle(capped) {
        fingerFollow.stop();
        progressAnimation.stop();
        const target = organized ? 1 : 0;
        // Shorter when the fingers already did part of the way, but never so short the ease-out can't be seen.
        progressAnimation.duration = container.effect.animationDuration * Math.max(0.5, Math.abs(target - progress));
        progressAnimation.from = progress;
        progressAnimation.to = target;
        progressAnimation.start();
    }

    function start() {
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

    // During a swipe the view chases the fingers at a capped speed, so a fast flick glides instead of jumping.
    FrameAnimation {
        id: fingerFollow
        onTriggered: {
            const dt = Math.min(frameTime, 0.05);
            const cap = container.effect.maxSpeed * dt;
            const diff = container.fingerTarget - container.progress;
            const step = diff * (1 - Math.exp(-dt / 0.035));
            container.progress += Math.max(-cap, Math.min(cap, step));
            if (Math.abs(container.fingerTarget - container.progress) < 0.001) {
                container.progress = container.fingerTarget;
                stop();
            }
        }
    }

    NumberAnimation {
        id: progressAnimation
        target: container
        property: "progress"
        easing.type: Easing.OutSine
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
                container.settle(true);
            }
        }
    }

    Keys.onEscapePressed: effect.deactivate(container.effect.animationDuration);

    Keys.priority: Keys.AfterItem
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
            text: i18nd("kwin", "No Windows")
        }
    }

    ColumnLayout {
        width: targetScreen.geometry.width
        height: targetScreen.geometry.height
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
                    // By device, not pointer type: Qt reports touchpad clicks as a finger.
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    // Right is a two-finger click or tap on the touchpad.
                    acceptedButtons: Qt.MiddleButton | Qt.RightButton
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
