// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A small window to rename a stack from its tile's menu. It is a real window (not a popup), so
// it is not cut off by the panel and takes keyboard focus. Renaming goes through `editor`.
Window {
    id: window

    property var editor: null
    property string stackId: ""

    function openFor(stackId, currentName) {
        window.stackId = stackId;
        nameField.text = currentName;
        show();
        requestActivate();
        nameField.selectAll();
        nameField.forceActiveFocus();
    }
    function commit() {
        if (editor && editor.renameStack(stackId, nameField.text)) {
            close();
        }
    }

    title: i18n("Rename Stack")
    flags: Qt.Dialog
    color: Kirigami.Theme.backgroundColor
    // Sized from constants and the layout, never from the window's own size (a binding loop).
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: layout.implicitHeight + 2 * Kirigami.Units.largeSpacing
    maximumHeight: minimumHeight
    width: minimumWidth
    height: minimumHeight

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        QQC2.TextField {
            id: nameField
            Layout.fillWidth: true
            placeholderText: i18n("Stack name")
            Keys.onReturnPressed: window.commit()
            Keys.onEnterPressed: window.commit()
            Keys.onEscapePressed: window.close()
        }
        QQC2.DialogButtonBox {
            Layout.fillWidth: true
            standardButtons: QQC2.DialogButtonBox.Ok | QQC2.DialogButtonBox.Cancel
            onAccepted: window.commit()
            onRejected: window.close()
        }
    }
}
