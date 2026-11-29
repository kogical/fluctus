// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Devices page: which devices appear (including per-device exclusion checkboxes), their order,
// the one shown in the panel, and access for receivers that need a udev rule before they report
// a battery.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property alias cfg_showStubs: showStubsCheck.checked
    property bool cfg_hideLinePower
    property alias cfg_sortOrder: sortCombo.currentIndex
    property string cfg_preferredDeviceId
    property var cfg_hiddenDeviceIds: []

    readonly property var devicesModel: Plasmoid.devicesModel
    readonly property var allDevices: devicesModel ? devicesModel.allDevices : []
    readonly property var needingAccess: devicesModel ? devicesModel.permissionNeededNames : []
    readonly property var sortDescriptions: [
        i18n("Computers and phones first, then whatever is running lowest."),
        i18n("The device that needs charging soonest comes first."),
        i18n("In alphabetical order.")
    ]

    function hiddenList() {
        if (!cfg_hiddenDeviceIds) {
            return [];
        }
        const out = [];
        for (let i = 0; i < cfg_hiddenDeviceIds.length; ++i) {
            out.push(String(cfg_hiddenDeviceIds[i]));
        }
        return out;
    }

    function isHidden(deviceId) {
        return hiddenList().indexOf(deviceId) !== -1;
    }

    function setDeviceVisible(deviceId, visible) {
        const list = hiddenList().filter(id => id !== deviceId);
        if (!visible) {
            list.push(deviceId);
        }
        cfg_hiddenDeviceIds = list;
    }

    function showAllDevices() {
        cfg_hiddenDeviceIds = [];
    }

    // Disconnected devices that are still in cfg_hiddenDeviceIds so the user can unhide them.
    readonly property var disconnectedHiddenIds: {
        const connectedIds = {};
        for (let i = 0; i < allDevices.length; ++i) {
            connectedIds[allDevices[i].deviceId] = true;
        }
        const out = [];
        const hidden = hiddenList();
        for (let i = 0; i < hidden.length; ++i) {
            if (!connectedIds[hidden[i]]) {
                out.push(hidden[i]);
            }
        }
        return out;
    }

    // Visible connected devices with a readable battery, for the single-device panel choice.
    readonly property var panelChoices: {
        const choices = [{ id: "", name: i18n("Automatic") }];
        let found = cfg_preferredDeviceId.length === 0;
        for (let i = 0; i < allDevices.length; ++i) {
            const d = allDevices[i];
            if (d && d.powerAvailable && !isHidden(d.deviceId)) {
                choices.push({ id: d.deviceId, name: d.name });
                found = found || d.deviceId === cfg_preferredDeviceId;
            }
        }
        if (!found) {
            choices.push({ id: cfg_preferredDeviceId, name: i18n("A device that isn't connected or is hidden") });
        }
        return choices;
    }

    Kirigami.FormLayout {
        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Visible Devices")
        }

        ColumnLayout {
            Kirigami.FormData.label: i18n("Include:")
            Layout.fillWidth: true
            Layout.maximumWidth: Kirigami.Units.gridUnit * 24
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                visible: page.allDevices.length === 0 && page.disconnectedHiddenIds.length === 0
                text: i18n("No battery devices detected right now.")
                color: Kirigami.Theme.disabledTextColor
            }

            Repeater {
                model: page.allDevices

                delegate: RowLayout {
                    id: deviceCheckRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.CheckBox {
                        id: devCheck
                        checked: !page.isHidden(deviceCheckRow.modelData.deviceId)
                        onToggled: page.setDeviceVisible(deviceCheckRow.modelData.deviceId, checked)
                    }

                    Kirigami.Icon {
                        source: deviceCheckRow.modelData.categoryIcon
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                        isMask: true
                        color: Kirigami.Theme.textColor
                        opacity: devCheck.checked ? 0.9 : 0.45
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: deviceCheckRow.modelData.name
                        elide: Text.ElideRight
                        opacity: devCheck.checked ? 1.0 : 0.55

                        TapHandler {
                            onTapped: page.setDeviceVisible(deviceCheckRow.modelData.deviceId, !devCheck.checked)
                        }
                    }

                    QQC2.Label {
                        text: deviceCheckRow.modelData.powerAvailable
                            ? deviceCheckRow.modelData.percentageText
                            : deviceCheckRow.modelData.unavailableLabel
                        font: Kirigami.Theme.smallFont
                        color: Kirigami.Theme.disabledTextColor
                    }
                }
            }

            Repeater {
                model: page.disconnectedHiddenIds

                delegate: RowLayout {
                    id: disconnectedRow
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.CheckBox {
                        checked: false
                        onToggled: page.setDeviceVisible(disconnectedRow.modelData, checked)
                    }

                    Kirigami.Icon {
                        source: "battery-missing-symbolic"
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                        isMask: true
                        color: Kirigami.Theme.textColor
                        opacity: 0.45
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: disconnectedRow.modelData
                        elide: Text.ElideMiddle
                        opacity: 0.55
                    }

                    QQC2.Label {
                        text: i18n("Disconnected")
                        font: Kirigami.Theme.smallFont
                        color: Kirigami.Theme.disabledTextColor
                    }
                }
            }

            QQC2.Button {
                visible: page.hiddenList().length > 0
                text: i18n("Show all hidden devices")
                icon.name: "view-visible"
                onClicked: page.showAllDevices()
            }
        }

        ConfigHint {
            text: i18n("Uncheck a device to hide it from the widget and the panel. You can also right-click a device in the widget to hide it.")
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Which Devices Appear")
        }

        QQC2.CheckBox {
            id: showStubsCheck
            Kirigami.FormData.label: i18n("Also show:")
            text: i18n("Devices that don't report a battery level")
        }

        QQC2.CheckBox {
            text: i18n("Power adapters")
            checked: !page.cfg_hideLinePower
            onToggled: page.cfg_hideLinePower = !checked
        }

        ConfigHint {
            text: i18n("Devices that are asleep, or that need access below, always appear unless unchecked above.")
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Order")
        }

        QQC2.ComboBox {
            id: sortCombo
            Kirigami.FormData.label: i18n("Sort:")
            model: [i18n("Most important first"), i18n("Lowest battery first"), i18n("By name")]
        }

        ConfigHint {
            text: page.sortDescriptions[Math.max(0, sortCombo.currentIndex)]
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Panel")
        }

        QQC2.ComboBox {
            Kirigami.FormData.label: i18n("Primary device:")
            model: page.panelChoices
            textRole: "name"
            currentIndex: Math.max(0, page.panelChoices.findIndex(c => c.id === page.cfg_preferredDeviceId))
            onActivated: page.cfg_preferredDeviceId = page.panelChoices[currentIndex].id
        }

        ConfigHint {
            text: i18n("Automatic picks the first device in the order above. Shown first in the panel, and on its own when multiple devices are off.")
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Access")
        }

        QQC2.Label {
            visible: page.needingAccess.length === 0
            Kirigami.FormData.label: i18n("Receivers:")
            text: i18n("Every connected device can be read.")
        }

        ConfigHint {
            visible: page.needingAccess.length === 0
            text: i18n("Receivers and headset dongles from Keychron, Logitech, Razer, Corsair, SteelSeries and other gaming brands only report their battery with permission from a udev rule, which comes with the widget. If one can't be read, this page shows how to fix it.")
        }

        Kirigami.InlineMessage {
            id: accessMessage
            Layout.fillWidth: true
            visible: page.needingAccess.length > 0
            type: Kirigami.MessageType.Warning
            text: i18np("Fluctus can't read the battery of %2 yet. Linux only lets apps talk to this kind of receiver with permission, which a small udev rule grants. Run the command below once in a terminal (it asks for your password), then unplug the receiver and plug it back in.",
                        "Fluctus can't read the batteries of %2 yet. Linux only lets apps talk to these receivers with permission, which a small udev rule grants. Run the command below once in a terminal (it asks for your password), then unplug the receivers and plug them back in.",
                        page.needingAccess.length, page.needingAccess.join(", "))
            actions: [
                Kirigami.Action {
                    icon.name: "edit-copy"
                    text: i18n("Copy command")
                    onTriggered: Plasmoid.copyToClipboard(Plasmoid.udevRuleCommand)
                },
                Kirigami.Action {
                    icon.name: "view-refresh"
                    text: i18n("Check again")
                    onTriggered: Plasmoid.refresh()
                }
            ]
        }

        QQC2.TextArea {
            visible: accessMessage.visible
            Layout.fillWidth: true
            Layout.maximumWidth: Kirigami.Units.gridUnit * 30
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.WrapAnywhere
            font.family: "monospace"
            text: Plasmoid.udevRuleCommand
            Accessible.name: i18n("Command that installs the udev rule")
        }
    }
}
