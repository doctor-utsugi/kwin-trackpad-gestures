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
    title: qsTr("Gestos del trackpad")
    width: Kirigami.Units.gridUnit * 40
    height: Kirigami.Units.gridUnit * 30
    minimumWidth: Kirigami.Units.gridUnit * 24
    minimumHeight: Kirigami.Units.gridUnit * 28

    property var slotMap: ({})
    property bool overview: true
    property int columns: 1
    property int rows: 1
    property int fingers: 3
    property bool dirty: false
    property var shortcutList: []

    readonly property var actionNames: ({
        "none": qsTr("Nada"),
        "expose": qsTr("Ver todas las ventanas"),
        "showdesktop": qsTr("Mostrar el escritorio"),
        "activities": qsTr("Cambiar de actividad"),
        "volume": qsTr("Volumen"),
        "brightness": qsTr("Brillo de pantalla"),
        "shortcut": qsTr("Atajo de KDE"),
        "command": qsTr("Comando")
    })
    readonly property var actionIcons: ({
        "none": "dialog-cancel",
        "expose": "window-duplicate",
        "showdesktop": "user-desktop",
        "activities": "activities",
        "volume": "audio-volume-high",
        "brightness": "brightness-high",
        "shortcut": "preferences-desktop-keyboard-shortcut",
        "command": "utilities-terminal"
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

    // What KWin itself does with this swipe, which nothing here can take away.
    function fixedOwner(f, dir) {
        const horizontal = dir === "left" || dir === "right";
        if (horizontal && columns > 1) return qsTr("Escritorios (KWin)");
        if (!horizontal && f === 3 && rows > 1) return qsTr("Escritorios (KWin)");
        return "";
    }

    function overviewClash(f, dir) {
        return overview && f === 4 && (dir === "up" || dir === "down");
    }

    function label(s) {
        if (s.action === "shortcut") return s.shortcut || actionNames.shortcut;
        if (s.action === "command") return s.command || actionNames.command;
        return actionNames[s.action] || s.action;
    }

    function setSlot(f, dir, value) {
        const copy = Object.assign({}, slotMap);
        // Activities always take both sides; dropping one side drops both.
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
    }

    readonly property bool anyOverviewClash: {
        for (const dir of ["up", "down"]) {
            const s = slot(4, dir);
            if (overviewClash(4, dir) && s.action !== "none") return true;
        }
        return false;
    }

    function openShortcut(dir) { shortcutDialog.target = dir; shortcutDialog.open(); }
    function openCommand(dir, text) { commandDialog.target = dir; commandField.text = text; commandDialog.open(); }

    Component.onCompleted: reload()

    pageStack.initialPage: Kirigami.ScrollablePage {
        title: win.title

        actions: [
            Kirigami.Action {
                text: qsTr("Deshacer cambios")
                icon.name: "edit-undo"
                enabled: win.dirty
                onTriggered: win.reload()
            },
            Kirigami.Action {
                text: qsTr("Aplicar")
                icon.name: "dialog-ok-apply"
                enabled: win.dirty
                onTriggered: {
                    const err = backend.save(win.slotMap, win.overview);
                    status.text = err ? err : qsTr("Aplicado. Ya puedes probarlo.");
                    status.type = err ? Kirigami.MessageType.Error : Kirigami.MessageType.Positive;
                    status.visible = true;
                    win.reload();
                }
            }
        ]

        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing

            Kirigami.InlineMessage {
                id: status
                Layout.fillWidth: true
                showCloseButton: true
                visible: false
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                type: Kirigami.MessageType.Warning
                visible: win.anyOverviewClash
                text: qsTr("La Vista general de KWin también usa cuatro dedos arriba y abajo: se dispararían las dos cosas. Apagarla quita Meta+W y Meta+G.")
                actions: Kirigami.Action {
                    text: qsTr("Apagar Vista general")
                    onTriggered: { win.overview = false; win.dirty = true; }
                }
            }

            QQC2.TabBar {
                Layout.alignment: Qt.AlignHCenter
                QQC2.TabButton { text: qsTr("3 dedos"); width: implicitWidth; onClicked: win.fingers = 3 }
                QQC2.TabButton { text: qsTr("4 dedos"); width: implicitWidth; onClicked: win.fingers = 4 }
            }

            GridLayout {
                Layout.alignment: Qt.AlignHCenter
                columns: 3
                rowSpacing: Kirigami.Units.largeSpacing
                columnSpacing: Kirigami.Units.largeSpacing

                Item { Layout.preferredWidth: 1 }
                SlotButton { w: win; dir: "up"; arrow: "go-up" }
                Item { Layout.preferredWidth: 1 }

                SlotButton { w: win; dir: "left"; arrow: "go-previous" }

                // The touchpad, with one dot per finger.
                Rectangle {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 13
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 8
                    radius: Kirigami.Units.cornerRadius * 2
                    color: Kirigami.Theme.alternateBackgroundColor
                    border.color: Kirigami.Theme.disabledTextColor
                    border.width: 1
                    Row {
                        anchors.centerIn: parent
                        spacing: Kirigami.Units.largeSpacing
                        Repeater {
                            model: win.fingers
                            Rectangle {
                                width: Kirigami.Units.gridUnit * 1.4; height: width; radius: width / 2
                                color: Kirigami.Theme.highlightColor
                                opacity: 0.8
                            }
                        }
                    }
                }

                SlotButton { w: win; dir: "right"; arrow: "go-next" }

                Item { Layout.preferredWidth: 1 }
                SlotButton { w: win; dir: "down"; arrow: "go-down" }
                Item { Layout.preferredWidth: 1 }
            }

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                opacity: 0.7
                text: qsTr("Pulsa una dirección para elegir qué hace. Volumen y brillo cambian mientras deslizas; los atajos y comandos se ejecutan al soltar. Lo que está en gris lo hace KWin por su cuenta y no se puede cambiar aquí.")
            }
        }
    }

    component SlotButton: QQC2.Button {
        id: btn
        property var w
        property string dir
        property string arrow
        readonly property var current: w.slot(btn.w.fingers, dir)
        readonly property string fixed: w.fixedOwner(btn.w.fingers, dir)
        readonly property bool clash: w.overviewClash(btn.w.fingers, dir) && current.action !== "none"

        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
        Layout.preferredHeight: Kirigami.Units.gridUnit * 3.2
        enabled: fixed === ""
        icon.name: fixed ? "object-locked" : w.actionIcons[current.action] || arrow
        text: fixed ? fixed : w.label(current)
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.text: clash ? qsTr("Choca con la Vista general de KWin") : qsTr("Deslizar hacia ") + ({up: "arriba", down: "abajo", left: "la izquierda", right: "la derecha"})[dir]

        // Red edge over the normal button when the swipe clashes with KWin's Overview.
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            radius: Kirigami.Units.cornerRadius
            border.width: 2
            border.color: Kirigami.Theme.negativeTextColor
            visible: btn.clash
        }

        onClicked: menu.popup()

        QQC2.Menu {
            id: menu
            Repeater {
                model: {
                    let list = ["none", "volume", "brightness", "shortcut", "command"];
                    if (btn.dir === "up") list.splice(1, 0, "expose");
                    if (btn.dir === "down") list.splice(1, 0, "showdesktop");
                    if (btn.dir === "left" || btn.dir === "right") list.splice(1, 0, "activities");
                    return list;
                }
                QQC2.MenuItem {
                    text: w.actionNames[modelData]
                    icon.name: w.actionIcons[modelData]
                    onTriggered: {
                        if (modelData === "shortcut") {
                            btn.w.openShortcut(btn.dir);
                        } else if (modelData === "command") {
                            btn.w.openCommand(btn.dir, btn.current.command || "");
                        } else {
                            w.setSlot(btn.w.fingers, btn.dir, { action: modelData });
                        }
                    }
                }
            }
        }
    }

    Kirigami.Dialog {
        id: commandDialog
        property string target
        title: qsTr("Comando al soltar el gesto")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        padding: Kirigami.Units.largeSpacing
        QQC2.TextField {
            id: commandField
            implicitWidth: Kirigami.Units.gridUnit * 24
            placeholderText: "spectacle -r"
        }
        onAccepted: if (commandField.text.trim()) win.setSlot(win.fingers, target, { action: "command", command: commandField.text.trim() })
    }

    Kirigami.Dialog {
        id: shortcutDialog
        property string target
        title: qsTr("Elige un atajo de KDE")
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
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 20
                clip: true
                model: win.shortcutList.filter(s => s.label.toLowerCase().includes(search.text.toLowerCase()))
                delegate: QQC2.ItemDelegate {
                    width: ListView.view.width
                    text: modelData.label
                    onClicked: {
                        win.setSlot(win.fingers, shortcutDialog.target, { action: "shortcut", component: modelData.component, shortcut: modelData.shortcut });
                        shortcutDialog.close();
                    }
                }
            }
        }
    }
}
