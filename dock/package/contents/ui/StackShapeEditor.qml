// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Edits the stack tile's corners by dragging two handles on the preview's top-right corner:
// the outer one sets where the curve starts (corner size), the inner one how far its control
// point reaches towards the corner (curve). Both values are 0..1 fractions, like StackShape.
// The editor never sets its own values: it reports them (`edited`) and shows what it is given,
// so the host's binding stays the single source of truth.
RowLayout {
    id: editor

    property real cornerSize: 0.28
    property real cornerCurve: 0.62
    readonly property real defaultSize: 0.28
    readonly property real defaultCurve: 0.62
    /// The user dragged a handle or pressed Reset: these are the new values.
    signal edited(real size, real curve)

    spacing: Kirigami.Units.largeSpacing

    Item {
        id: canvas
        readonly property real pad: Kirigami.Units.gridUnit
        readonly property real side: Kirigami.Units.gridUnit * 7
        // Top edge positions of the two handles, in canvas coordinates.
        readonly property real cornerX: pad + side
        readonly property real startX: cornerX - editor.cornerSize * side
        readonly property real controlX: startX + editor.cornerCurve * editor.cornerSize * side

        implicitWidth: side + 2 * pad
        implicitHeight: side + 2 * pad

        StackShape {
            x: canvas.pad
            y: canvas.pad
            width: canvas.side
            height: canvas.side
            cornerSize: editor.cornerSize
            cornerCurve: editor.cornerCurve
            fillColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.12)
            strokeColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.6)
            strokeWidth: 1.5
        }

        // The control arm, like a vector editor's Bézier handle.
        Rectangle {
            x: canvas.startX
            y: canvas.pad - 0.5
            width: Math.max(0, canvas.controlX - canvas.startX)
            height: 1
            color: Kirigami.Theme.highlightColor
        }

        Repeater {
            model: [
                { which: "size", tip: i18n("Drag along the edge: where the corner starts") },
                { which: "curve", tip: i18n("Drag along the edge: how far the curve reaches into the corner") }
            ]
            delegate: Rectangle {
                id: handle
                required property var modelData
                readonly property bool isSize: modelData.which === "size"
                readonly property real size: Kirigami.Units.gridUnit * 0.8

                width: size
                height: size
                radius: isSize ? size / 2 : 2
                x: (isSize ? canvas.startX : canvas.controlX) - size / 2
                y: canvas.pad - size / 2
                color: drag.containsMouse || drag.pressed ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
                border.color: Kirigami.Theme.highlightColor
                border.width: 2

                QQC2.ToolTip.text: modelData.tip
                QQC2.ToolTip.visible: drag.containsMouse && !drag.pressed
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                MouseArea {
                    id: drag
                    anchors.fill: parent
                    anchors.margins: -Kirigami.Units.smallSpacing
                    hoverEnabled: true
                    cursorShape: Qt.SizeHorCursor
                    preventStealing: true
                    onPositionChanged: mouse => {
                        if (!pressed) {
                            return;
                        }
                        const x = mapToItem(canvas, mouse.x, mouse.y).x;
                        if (handle.isSize) {
                            const size = Math.max(0, Math.min(0.5, (canvas.cornerX - x) / canvas.side));
                            editor.edited(Math.round(size * 100) / 100, editor.cornerCurve);
                        } else if (editor.cornerSize > 0) {
                            const reach = (x - canvas.startX) / (editor.cornerSize * canvas.side);
                            editor.edited(editor.cornerSize, Math.round(Math.max(0, Math.min(1, reach)) * 100) / 100);
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.alignment: Qt.AlignVCenter
        spacing: Kirigami.Units.smallSpacing

        QQC2.Label {
            text: i18n("Corner size: %1%", Math.round(editor.cornerSize * 200))
        }
        QQC2.Label {
            text: i18n("Curve: %1%", Math.round(editor.cornerCurve * 100))
        }
        QQC2.Button {
            icon.name: "edit-undo"
            text: i18n("Reset")
            enabled: editor.cornerSize !== editor.defaultSize || editor.cornerCurve !== editor.defaultCurve
            onClicked: editor.edited(editor.defaultSize, editor.defaultCurve)
        }
    }
}
