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
    // The search field is built once the swipe ends; building it as the swipe starts stalls KWin.
    property bool searchReady: false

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

    // capped: after a swipe, which keeps going with the fingers' momentum and slows into place, under
    // releaseSpeed. A click, Esc or a shortcut eases in and out instead.
    function settle(capped) {
        fingerFollow.stop();
        progressAnimation.stop();
        const target = organized ? 1 : 0;
        let duration = container.effect.animationDuration;
        if (capped) {
            progressAnimation.easing.type = Easing.OutCubic;
            // OutCubic starts at three times its average speed; stretch it so that peak stays under releaseSpeed.
            if (container.effect.releaseSpeed > 0) {
                duration = Math.max(duration, 3000 * Math.abs(target - progress) / container.effect.releaseSpeed);
            }
        } else {
            progressAnimation.easing.type = Easing.InOutCubic;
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
