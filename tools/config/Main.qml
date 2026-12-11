/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: win
    title: qsTr("Trackpad Gestures")
    width: Kirigami.Units.gridUnit * 44
    height: Kirigami.Units.gridUnit * 38
    minimumWidth: Kirigami.Units.gridUnit * 30
    minimumHeight: Kirigami.Units.gridUnit * 30

    property var slotMap: ({})
    property bool overview: true
    property int columns: 1
    property int rows: 1
    property int fingers: 3
    property bool dirty: false
    property bool applied: false
    property var shortcutList: []
    property string pickerDir: ""

    readonly property var directions: ["up", "down", "left", "right"]
    readonly property var dirNames: ({ up: qsTr("Swipe up"), down: qsTr("Swipe down"), left: qsTr("Swipe left"), right: qsTr("Swipe right") })

    readonly property var actionNames: ({
        none: qsTr("Nothing"),
        expose: qsTr("Show all windows"),
        showdesktop: qsTr("Show desktop"),
        activities: qsTr("Switch activity"),
        volume: qsTr("Volume"),
        brightness: qsTr("Screen brightness"),
        shortcut: qsTr("KDE shortcut"),
        command: qsTr("Command")
    })
    readonly property var actionHints: ({
        none: qsTr("The swipe does nothing"),
        expose: qsTr("Windows follow your fingers"),
        showdesktop: qsTr("Windows follow your fingers"),
        activities: qsTr("Slides with your fingers, both sides"),
        volume: qsTr("Changes while you swipe"),
        brightness: qsTr("Changes while you swipe"),
        shortcut: qsTr("Runs when you lift your fingers"),
        command: qsTr("Runs when you lift your fingers")
    })
    readonly property var actionIcons: ({
        none: "dialog-cancel",
        expose: "window-duplicate",
        showdesktop: "user-desktop",
        activities: "activities",
        volume: "audio-volume-high",
        brightness: "brightness-high",
        shortcut: "preferences-desktop-keyboard-shortcut",
        command: "utilities-terminal"
    })

    function reload() {
        const d = backend.load();
        slotMap = d.slots;
        overview = d.overview;
        columns = d.desktopColumns;
        rows = d.desktopRows;
        dirty = false;
    }

    function slot(f, dir) {
        return slotMap[f + "-" + dir] || { action: "none" };
    }

    // KWin switches desktops with 3 and 4 fingers sideways, and with 3 up/down when desktops are stacked.
    function locked(f, dir) {
        const horizontal = dir === "left" || dir === "right";
        if (horizontal && f <= 4 && columns > 1) return true;
        if (!horizontal && f === 3 && rows > 1) return true;
        return false;
    }

    function overviewClash(f, dir) {
        return overview && f === 4 && (dir === "up" || dir === "down") && slot(f, dir).action !== "none";
    }

    function labelFor(s) {
        if (s.action === "shortcut" && s.shortcut) return s.shortcut;
        if (s.action === "command" && s.command) return s.command;
        return actionNames[s.action] || s.action;
    }

    function setSlot(f, dir, value) {
        const copy = Object.assign({}, slotMap);
        // Activities always take both sides; replacing one side drops both.
        for (const side of ["left", "right"]) {
            if ((dir === "left" || dir === "right") && copy[f + "-" + side] && copy[f + "-" + side].action === "activities") {
                delete copy[f + "-" + side];
            }
        }
        // Each animated effect lives on one finger count only.
        if (["expose", "showdesktop", "activities"].includes(value.action)) {
            for (const k in copy) {
                if (copy[k].action === value.action) delete copy[k];
            }
        }
        if (value.action === "activities") {
            copy[f + "-left"] = value;
            copy[f + "-right"] = value;
        } else if (value.action === "none") {
            delete copy[f + "-" + dir];
        } else {
            copy[f + "-" + dir] = value;
        }
        slotMap = copy;
        dirty = true;
        applied = false;
    }

    function openPicker(dir) {
        pickerDir = dir;
        picker.open();
    }

    function choose(action) {
        picker.close();
        if (action === "shortcut") {
            shortcutDialog.open();
        } else if (action === "command") {
            commandField.text = slot(fingers, pickerDir).command || "";
            commandDialog.open();
        } else {
            setSlot(fingers, pickerDir, { action: action });
        }
    }

    readonly property bool anyOverviewClash: overviewClash(4, "up") || overviewClash(4, "down")

    readonly property var summary: {
        const out = [];
        for (let f = 3; f <= 5; ++f) {
            for (const d of directions) {
                if (locked(f, d)) {
                    out.push({ where: qsTr("%1 fingers %2").arg(f).arg(d), what: qsTr("Switch desktop (KDE)") });
                } else if (slot(f, d).action !== "none") {
                    out.push({ where: qsTr("%1 fingers %2").arg(f).arg(d), what: labelFor(slot(f, d)) });
                }
            }
        }
        return out;
    }

    Component.onCompleted: reload()

    pageStack.initialPage: Kirigami.ScrollablePage {
        title: win.title
        globalToolBarStyle: Kirigami.ApplicationHeaderStyle.None

        footer: QQC2.ToolBar {
            position: QQC2.ToolBar.Footer
            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    text: win.applied ? qsTr("Applied. Try it on the trackpad.") : win.dirty ? qsTr("Unsaved changes") : qsTr("No changes")
                    color: win.applied ? Kirigami.Theme.positiveTextColor : win.dirty ? Kirigami.Theme.neutralTextColor : Kirigami.Theme.disabledTextColor
                }
                QQC2.Button {
                    text: qsTr("Reset")
                    icon.name: "edit-undo"
                    enabled: win.dirty
                    onClicked: win.reload()
                }
                QQC2.Button {
                    text: qsTr("Apply")
                    icon.name: "dialog-ok-apply"
                    enabled: win.dirty
                    highlighted: true
                    onClicked: {
                        const err = backend.save(win.slotMap, win.overview);
                        win.reload();
                        if (err) {
                            errorMessage.text = err;
                            errorMessage.visible = true;
                        } else {
                            win.applied = true;
                        }
                    }
                }
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Heading {
                        text: qsTr("Trackpad Gestures")
                        level: 1
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.75
                        text: qsTr("Choose what each swipe does. Click a direction to change it.")
                    }
                }

                // Finger count as a segmented control.
                Row {
                    spacing: 0
                    Repeater {
                        model: [3, 4, 5]
                        QQC2.Button {
                            text: qsTr("%1 fingers").arg(modelData)
                            checkable: true
                            checked: win.fingers === modelData
                            onClicked: win.fingers = modelData
                        }
                    }
                }
            }

            Kirigami.InlineMessage {
                id: errorMessage
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                showCloseButton: true
                visible: false
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                type: Kirigami.MessageType.Warning
                visible: win.anyOverviewClash
                text: qsTr("KDE's Overview also uses four fingers up and down, so both would run. Turning Overview off also turns off Meta+W and Meta+G.")
                actions: Kirigami.Action {
                    text: qsTr("Turn off Overview")
                    icon.name: "window-close"
                    onTriggered: { win.overview = false; win.dirty = true; win.applied = false; }
                }
            }

            GridLayout {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                columns: 3
                rowSpacing: Kirigami.Units.largeSpacing
                columnSpacing: Kirigami.Units.largeSpacing

                Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }
                SlotCard { w: win; dir: "up" }
                Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }

                SlotCard { w: win; dir: "left" }

                // The trackpad, with one dot per finger.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1.25
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 9
                    radius: Kirigami.Units.cornerRadius * 3
                    color: Kirigami.Theme.alternateBackgroundColor
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                    border.width: 1
                    Column {
                        anchors.centerIn: parent
                        spacing: Kirigami.Units.largeSpacing
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: Kirigami.Units.largeSpacing
                            Repeater {
                                model: win.fingers
                                Rectangle {
                                    width: Kirigami.Units.gridUnit * 1.3; height: width; radius: width / 2
                                    color: Kirigami.Theme.highlightColor
                                }
                            }
                        }
                        QQC2.Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("%1 fingers").arg(win.fingers)
                            opacity: 0.6
                            font: Kirigami.Theme.smallFont
                        }
                    }
                }

                SlotCard { w: win; dir: "right" }

                Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }
                SlotCard { w: win; dir: "down" }
                Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
            }

            QQC2.Label {
                text: qsTr("ALL GESTURES")
                font: Kirigami.Theme.smallFont
                opacity: 0.6
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: Kirigami.Units.gridUnit
                rowSpacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: win.summary
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        QQC2.Label { text: modelData.where; opacity: 0.7; font: Kirigami.Theme.smallFont }
                        Item { Layout.fillWidth: true }
                        QQC2.Label { text: modelData.what; font: Kirigami.Theme.smallFont; elide: Text.ElideRight; Layout.maximumWidth: Kirigami.Units.gridUnit * 9 }
                    }
                }
            }
        }
    }

    component SlotCard: QQC2.AbstractButton {
        id: card
        property var w
        property string dir
        readonly property var current: w.slot(w.fingers, dir)
        readonly property bool isLocked: w.locked(w.fingers, dir)
        readonly property bool clash: w.overviewClash(w.fingers, dir)

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.minimumHeight: Kirigami.Units.gridUnit * 4.5
        enabled: !isLocked
        hoverEnabled: true
        padding: Kirigami.Units.largeSpacing
        Accessible.name: w.dirNames[dir] + ": " + (isLocked ? qsTr("Switch desktop") : w.labelFor(current))
        onClicked: w.openPicker(dir)

        background: Rectangle {
            radius: Kirigami.Units.cornerRadius * 2
            color: card.isLocked ? "transparent" : card.down ? Qt.alpha(Kirigami.Theme.highlightColor, 0.2) : Kirigami.Theme.backgroundColor
            border.width: card.clash || card.hovered || card.visualFocus ? 2 : 1
            border.color: card.clash ? Kirigami.Theme.neutralTextColor
                        : card.hovered || card.visualFocus ? Kirigami.Theme.highlightColor
                        : Qt.alpha(Kirigami.Theme.textColor, card.isLocked ? 0.15 : 0.25)
        }

        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Icon {
                source: card.isLocked ? "object-locked" : card.w.actionIcons[card.current.action]
                implicitWidth: Kirigami.Units.iconSizes.medium
                implicitHeight: implicitWidth
                opacity: card.isLocked ? 0.5 : 1
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC2.Label {
                    text: card.w.dirNames[card.dir].toUpperCase()
                    font: Kirigami.Theme.smallFont
                    opacity: 0.6
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: card.isLocked ? qsTr("Switch desktop") : card.w.labelFor(card.current)
                    font.bold: true
                    elide: Text.ElideRight
                    opacity: card.isLocked ? 0.6 : 1
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: card.isLocked ? qsTr("Built into KDE, can't be changed")
                        : card.clash ? qsTr("Clashes with Overview")
                        : card.w.actionHints[card.current.action]
                    font: Kirigami.Theme.smallFont
                    color: card.clash ? Kirigami.Theme.neutralTextColor : Kirigami.Theme.textColor
                    opacity: card.clash ? 1 : 0.7
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    component OptionButton: QQC2.ItemDelegate {
        id: opt
        property var w
        property string kind
        Layout.fillWidth: true
        highlighted: w.slot(w.fingers, w.pickerDir).action === kind
        onClicked: w.choose(kind)
        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Icon {
                source: opt.w.actionIcons[opt.kind]
                implicitWidth: Kirigami.Units.iconSizes.smallMedium
                implicitHeight: implicitWidth
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC2.Label { text: opt.w.actionNames[opt.kind] + (opt.kind === "shortcut" || opt.kind === "command" ? "…" : ""); font.bold: true }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: opt.w.actionHints[opt.kind]
                    font: Kirigami.Theme.smallFont
                    opacity: 0.7
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    Kirigami.Dialog {
        id: picker
        title: win.pickerDir ? qsTr("%1 with %2 fingers").arg(win.dirNames[win.pickerDir]).arg(win.fingers) : ""
        preferredWidth: Kirigami.Units.gridUnit * 34
        standardButtons: Kirigami.Dialog.Cancel
        padding: Kirigami.Units.largeSpacing

        GridLayout {
            columns: 3
            columnSpacing: Kirigami.Units.largeSpacing
            rowSpacing: Kirigami.Units.smallSpacing

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                QQC2.Label { text: qsTr("WINDOW EFFECTS"); font: Kirigami.Theme.smallFont; opacity: 0.6 }
                OptionButton {
                    w: win
                    kind: win.pickerDir === "up" ? "expose" : win.pickerDir === "down" ? "showdesktop" : "activities"
                }
                OptionButton { w: win; kind: "none" }
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                QQC2.Label { text: qsTr("ADJUST"); font: Kirigami.Theme.smallFont; opacity: 0.6 }
                OptionButton { w: win; kind: "volume" }
                OptionButton { w: win; kind: "brightness" }
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                QQC2.Label { text: qsTr("RUN"); font: Kirigami.Theme.smallFont; opacity: 0.6 }
                OptionButton { w: win; kind: "shortcut" }
                OptionButton { w: win; kind: "command" }
            }
        }
    }

    Kirigami.Dialog {
        id: commandDialog
        title: qsTr("Command to run when you lift your fingers")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        padding: Kirigami.Units.largeSpacing
        QQC2.TextField {
            id: commandField
            implicitWidth: Kirigami.Units.gridUnit * 24
            placeholderText: "spectacle -r"
            onAccepted: commandDialog.accept()
        }
        onAccepted: if (commandField.text.trim()) win.setSlot(win.fingers, win.pickerDir, { action: "command", command: commandField.text.trim() })
    }

    Kirigami.Dialog {
        id: shortcutDialog
        title: qsTr("Choose a KDE shortcut")
        preferredWidth: Kirigami.Units.gridUnit * 28
        preferredHeight: Kirigami.Units.gridUnit * 26
        onOpened: {
            if (win.shortcutList.length === 0) win.shortcutList = backend.shortcuts();
            search.text = "";
            search.forceActiveFocus();
        }

        ColumnLayout {
            Kirigami.SearchField {
                id: search
                Layout.fillWidth: true
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 20
                clip: true
                model: win.shortcutList.filter(s => s.label.toLowerCase().includes(search.text.toLowerCase()))
                delegate: QQC2.ItemDelegate {
                    width: ListView.view.width
                    text: modelData.label
                    onClicked: {
                        win.setSlot(win.fingers, win.pickerDir, { action: "shortcut", component: modelData.component, shortcut: modelData.shortcut });
                        shortcutDialog.close();
                    }
                }
            }
        }
    }
}
