// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Presets page: whole widgets to start from (what to show, the look, the glass, the blocks), each
// with a live preview. Selecting only selects; Apply writes it (see docs/ui/settings-pages.md).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

import "Presets.js" as Presets

KCM.SimpleKCM {
    id: page

    // Every key a preset writes must be declared so Plasma loads and saves it.
    property string cfg_activePreset
    property int cfg_mode
    property int cfg_cardLayout
    property int cfg_look
    property bool cfg_coverTint
    property int cfg_surfaceMaterial
    property int cfg_cornerRadius
    property string cfg_cardBlocks
    property string cfg_rowBlocks

    property bool lightWallpaper: false
    readonly property bool liquidAvailable: Plasmoid.glassEffectState === 2

    /// Preset picked on this page; nothing is written until Apply/OK.
    property var selectedPreset: null
    /// Read by Plasma's settings window: enables Apply while the selection would change something.
    property bool unsavedChanges: false

    /// A preset's values with its block specs normalised, as they would be saved.
    function valuesOf(preset) {
        const values = Object.assign({}, preset.values);
        values.cardBlocks = Plasmoid.formatBlocks(Plasmoid.blocks(values.cardBlocks, 0));
        values.rowBlocks = Plasmoid.formatBlocks(Plasmoid.blocks(values.rowBlocks, 1));
        return values;
    }

    function selectPreset(preset) {
        selectedPreset = preset;
        const values = valuesOf(preset);
        let changed = preset.id !== Plasmoid.configuration.activePreset;
        for (const key in values) {
            if (values[key] !== Plasmoid.configuration[key]) {
                changed = true;
            }
        }
        unsavedChanges = changed;
    }

    // Called by Plasma's settings window on Apply/OK, before it saves the cfg_ values.
    function saveConfig() {
        if (!selectedPreset) {
            return;
        }
        const values = valuesOf(selectedPreset);
        for (const key in values) {
            page["cfg_" + key] = values[key];
        }
        cfg_activePreset = selectedPreset.id;
        unsavedChanges = false;
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: i18n("Pick a widget to start from. You can change any part of it afterwards on the other pages.")
        }

        GlassEffectNotice {}

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            QQC2.Switch {
                text: i18n("Light wallpaper")
                checked: page.lightWallpaper
                onToggled: page.lightWallpaper = checked
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: page.selectedPreset !== null
            type: page.unsavedChanges ? Kirigami.MessageType.Positive : Kirigami.MessageType.Information
            text: !page.selectedPreset ? ""
                : page.unsavedChanges
                    ? i18n("%1 is selected. Press Apply to use it.", i18n(page.selectedPreset.name))
                    : i18n("The widget is already set up as %1, so there is nothing to apply.", i18n(page.selectedPreset.name))
        }

        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 17)))
            columnSpacing: Kirigami.Units.largeSpacing
            rowSpacing: Kirigami.Units.largeSpacing

            Repeater {
                model: Presets.presets

                QQC2.ItemDelegate {
                    id: card
                    required property var modelData
                    required property int index
                    readonly property bool current: page.selectedPreset
                        ? page.selectedPreset.id === modelData.id
                        : Plasmoid.configuration.activePreset === modelData.id
                    readonly property bool inUse: Plasmoid.configuration.activePreset === modelData.id
                    readonly property bool fallsBack: Presets.usesLiquidGlass(modelData) && !page.liquidAvailable

                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 17
                    padding: Kirigami.Units.smallSpacing
                    highlighted: current
                    onClicked: page.selectPreset(modelData)

                    Accessible.name: modelData.name
                    Accessible.description: modelData.description

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Kirigami.Units.gridUnit * 8
                            radius: Kirigami.Units.cornerRadius
                            color: "transparent"
                            border.width: card.current ? 2 : 1
                            border.color: card.current ? Kirigami.Theme.highlightColor
                                : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.15)
                            clip: true

                            MediaPreview {
                                anchors.fill: parent
                                anchors.margins: parent.border.width
                                kind: card.modelData.preview
                                look: card.modelData.values.look
                                coverTint: card.modelData.values.coverTint
                                material: card.modelData.values.surfaceMaterial
                                cornerRadius: card.modelData.values.cornerRadius
                                cardBlocks: card.modelData.values.cardBlocks
                                cardLayout: card.modelData.values.cardLayout
                                rowBlocks: card.modelData.values.rowBlocks
                                wallpaper: page.lightWallpaper ? 1 : 0
                                liquidAvailable: page.liquidAvailable
                                sample: card.index % 3
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Kirigami.Heading {
                                Layout.fillWidth: true
                                level: 4
                                text: i18n(card.modelData.name)
                                elide: Text.ElideRight
                            }
                            Kirigami.Icon {
                                visible: card.inUse
                                source: "checkmark"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            }
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                            text: i18n(card.modelData.description)
                        }
                        QQC2.Label {
                            visible: card.fallsBack
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font: Kirigami.Theme.smallFont
                            color: Kirigami.Theme.neutralTextColor
                            text: i18n("Shows as Frosted until Fluctus Glass is running.")
                        }
                    }
                }
            }
        }
    }
}
