// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Modal Kirigami dialog letting any QML app or Plasma applet customize Fluctus Liquid Glass for
// its own surfaces: Global Default / Light / Medium / Full / Crystal / Plain Blur / Off presets,
// Reset to Global Defaults, and full material + pointer sliders with live preview.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kogical.FluctusGlass

Kirigami.Dialog {
    id: dialog

    /// JSON profile string (bind directly to Plasmoid.configuration.glassProfile or app settings).
    property string profile: '{"preset":"global"}'

    /// Emitted when the user accepts the dialog.
    signal profileApplied(string profile)

    title: qsTr("Liquid Glass Settings")
    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
    preferredWidth: Kirigami.Units.gridUnit * 32
    preferredHeight: Kirigami.Units.gridUnit * 36
    padding: Kirigami.Units.largeSpacing
    rightPadding: Kirigami.Units.largeSpacing * 2

    property string _initialProfile: '{"preset":"global"}'
    property bool _syncing: false

    readonly property var _presets: [
        { id: "global",  label: qsTr("Global Default") },
        { id: "light",   label: qsTr("Light") },
        { id: "medium",  label: qsTr("Medium") },
        { id: "full",    label: qsTr("Full") },
        { id: "crystal", label: qsTr("Crystal") },
        { id: "plain",   label: qsTr("Plain Blur") },
        { id: "none",    label: qsTr("Off") }
    ]

    // Rounded Breeze-style section card matching QGroupBox in Desktop Effects.
    component SectionCard: QQC2.GroupBox {
        id: card
        Layout.fillWidth: true
        padding: Kirigami.Units.largeSpacing
        topPadding: padding + (label && label.implicitHeight > 0 ? label.implicitHeight + Kirigami.Units.smallSpacing : 0)

        label: QQC2.Label {
            x: card.leftPadding
            y: card.padding
            width: card.availableWidth
            text: card.title
            color: Kirigami.Theme.textColor
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: "transparent"
            border.width: 1
            border.color: Kirigami.ColorUtils.linearInterpolation(
                Kirigami.Theme.backgroundColor,
                Kirigami.Theme.textColor,
                Kirigami.Theme.frameContrast
            )
        }
    }

    // Smooth Breeze slider without tickmarks, matching QSlider in Desktop Effects.
    component SmoothSlider: QQC2.Slider {
        Layout.fillWidth: true
        Kirigami.StyleHints.tickMarkStepSize: -1
    }

    // Right-aligned form label.
    component FieldLabel: QQC2.Label {
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }

    // Fixed-width right-aligned tabular readout.
    component ValueReadout: QQC2.Label {
        Layout.minimumWidth: Kirigami.Units.gridUnit * 3.5
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        horizontalAlignment: Text.AlignRight
        font.features: { "tnum": 1 }
    }

    GlassProfile {
        id: model
        onJsonChanged: {
            if (!dialog._syncing) {
                dialog._syncing = true;
                dialog.profile = json;
                dialog._syncing = false;
            }
        }
    }

    onProfileChanged: {
        if (!_syncing) {
            _syncing = true;
            model.loadJson(profile);
            _syncing = false;
        }
    }

    onAboutToShow: {
        _syncing = true;
        model.loadJson(profile);
        _initialProfile = model.json;
        _syncing = false;
    }

    onAccepted: {
        _initialProfile = model.json;
        profileApplied(model.json);
    }

    onRejected: {
        if (model.json !== _initialProfile) {
            _syncing = true;
            model.loadJson(_initialProfile);
            dialog.profile = _initialProfile;
            _syncing = false;
        }
    }

    ColorDialog {
        id: tintDialog
        title: qsTr("Glass Tint Color")
        selectedColor: model.tintColor
        onAccepted: model.tintColor = selectedColor
    }

    customFooterActions: [
        Kirigami.Action {
            text: qsTr("Reset to Global Defaults")
            icon.name: "edit-undo"
            enabled: !model.followGlobal
            onTriggered: model.resetToGlobal()
        }
    ]

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            text: qsTr("Customize Liquid Glass for this app only. Choose a preset or adjust the sliders below; Global Default tracks your Desktop Effects settings automatically.")
            wrapMode: Text.WordWrap
        }

        SectionCard {
            title: qsTr("Preset")

            GridLayout {
                anchors.fill: parent
                columns: 4
                columnSpacing: Kirigami.Units.smallSpacing
                rowSpacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: dialog._presets
                    delegate: QQC2.Button {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.label
                        checkable: true
                        checked: model.preset === modelData.id
                        onClicked: model.applyPreset(modelData.id)
                    }
                }
            }
        }

        SectionCard {
            title: qsTr("Material")
            enabled: model.mode === "glass"

            GridLayout {
                anchors.fill: parent
                columns: 3
                columnSpacing: Kirigami.Units.largeSpacing
                rowSpacing: Kirigami.Units.smallSpacing

                FieldLabel { text: qsTr("Overall intensity:") }
                SmoothSlider {
                    from: 0; to: 2; stepSize: 0.01
                    value: model.intensity
                    onMoved: model.intensity = value
                }
                ValueReadout { text: Math.round(model.intensity * 100) + "%" }

                FieldLabel { text: qsTr("Refraction:") }
                SmoothSlider {
                    from: 0; to: 128; stepSize: 1
                    value: model.refraction
                    onMoved: model.refraction = value
                }
                ValueReadout { text: Math.round(model.refraction) + " px" }

                FieldLabel { text: qsTr("Glass thickness:") }
                SmoothSlider {
                    from: 0; to: 128; stepSize: 1
                    value: model.bezel
                    onMoved: model.bezel = value
                }
                ValueReadout { text: Math.round(model.bezel) + " px" }

                FieldLabel { text: qsTr("Magnification:") }
                SmoothSlider {
                    from: 0; to: 0.30; stepSize: 0.01
                    value: model.magnify
                    onMoved: model.magnify = value
                }
                ValueReadout { text: Math.round(model.magnify * 100) + "%" }

                FieldLabel { text: qsTr("Color fringing:") }
                SmoothSlider {
                    from: 0; to: 1; stepSize: 0.01
                    value: model.dispersion
                    onMoved: model.dispersion = value
                }
                ValueReadout { text: Math.round(model.dispersion * 100) + "%" }

                FieldLabel { text: qsTr("Frost:") }
                SmoothSlider {
                    from: 0; to: 1; stepSize: 0.01
                    value: model.frost
                    onMoved: model.frost = value
                }
                ValueReadout { text: Math.round(model.frost * 100) + "%" }

                FieldLabel { text: qsTr("Saturation:") }
                SmoothSlider {
                    from: 0; to: 3; stepSize: 0.01
                    value: model.saturation
                    onMoved: model.saturation = value
                }
                ValueReadout { text: Math.round(model.saturation * 100) + "%" }

                FieldLabel { text: qsTr("Brightness:") }
                SmoothSlider {
                    from: 0.5; to: 2; stepSize: 0.01
                    value: model.brightness
                    onMoved: model.brightness = value
                }
                ValueReadout { text: Math.round(model.brightness * 100) + "%" }

                FieldLabel { text: qsTr("Tint:") }
                QQC2.AbstractButton {
                    id: tintSwatch
                    Layout.columnSpan: 2
                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                    implicitWidth: Math.max(Kirigami.Units.gridUnit * 5, tintLabel.implicitWidth + Kirigami.Units.largeSpacing * 2)
                    implicitHeight: tintLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                    onClicked: tintDialog.open()

                    readonly property real luma: 0.2126 * model.tintColor.r + 0.7152 * model.tintColor.g + 0.0722 * model.tintColor.b

                    background: Rectangle {
                        radius: Kirigami.Units.cornerRadius
                        color: model.tintColor
                        border.width: 1
                        border.color: tintSwatch.hovered
                            ? Kirigami.Theme.hoverColor
                            : Kirigami.ColorUtils.linearInterpolation(
                                Kirigami.Theme.backgroundColor,
                                Kirigami.Theme.textColor,
                                Kirigami.Theme.frameContrast
                            )
                    }

                    contentItem: QQC2.Label {
                        id: tintLabel
                        text: model.tintColor.toString().toUpperCase()
                        color: tintSwatch.luma > 0.5 ? "#111111" : "#ffffff"
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.features: { "tnum": 1 }
                    }
                }

                FieldLabel { text: qsTr("Tint strength:") }
                SmoothSlider {
                    from: 0; to: 1; stepSize: 0.01
                    value: model.tintStrength
                    onMoved: model.tintStrength = value
                }
                ValueReadout { text: Math.round(model.tintStrength * 100) + "%" }

                FieldLabel { text: qsTr("Edge highlight:") }
                SmoothSlider {
                    from: 0; to: 2; stepSize: 0.01
                    value: model.highlight
                    onMoved: model.highlight = value
                }
                ValueReadout { text: Math.round(model.highlight * 100) + "%" }

                FieldLabel { text: qsTr("Edge shading:") }
                SmoothSlider {
                    from: 0; to: 1; stepSize: 0.01
                    value: model.edgeShade
                    onMoved: model.edgeShade = value
                }
                ValueReadout { text: Math.round(model.edgeShade * 100) + "%" }

                FieldLabel { text: qsTr("Sheen:") }
                SmoothSlider {
                    from: 0; to: 1; stepSize: 0.01
                    value: model.sheen
                    onMoved: model.sheen = value
                }
                ValueReadout { text: Math.round(model.sheen * 100) + "%" }
            }
        }

        SectionCard {
            title: qsTr("Pointer")
            enabled: model.mode === "glass"

            GridLayout {
                anchors.fill: parent
                columns: 3
                columnSpacing: Kirigami.Units.largeSpacing
                rowSpacing: Kirigami.Units.smallSpacing

                QQC2.CheckBox {
                    Layout.columnSpan: 3
                    text: qsTr("Light and lens follow the pointer")
                    checked: model.pointerEffects
                    onToggled: model.pointerEffects = checked
                }

                FieldLabel {
                    text: qsTr("Lens bulge:")
                    enabled: model.pointerEffects
                }
                SmoothSlider {
                    enabled: model.pointerEffects
                    from: 0; to: 32; stepSize: 1
                    value: model.pointerBulge
                    onMoved: model.pointerBulge = value
                }
                ValueReadout {
                    enabled: model.pointerEffects
                    text: Math.round(model.pointerBulge) + " px"
                }
            }
        }
    }
}
