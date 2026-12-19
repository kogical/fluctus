// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shown on normal settings pages while Live Preview Mode is active on the widget.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

Kirigami.InlineMessage {
    Layout.fillWidth: true
    visible: Plasmoid.previewMode
    type: Kirigami.MessageType.Information
    text: i18n("Live preview mode is active on the widget. Settings on this page are temporarily disabled until you exit preview.")
    actions: [
        Kirigami.Action {
            icon.name: "dialog-close"
            text: i18n("Exit Preview")
            onTriggered: Plasmoid.previewMode = false
        }
    ]
}
