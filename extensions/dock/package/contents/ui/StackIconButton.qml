// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.iconthemes as KIconThemes
import org.kde.kirigami as Kirigami

// A button showing an icon that opens KDE's icon chooser. It never stores anything: the host
// handles `iconPicked`. No Fluctus imports.
QQC2.Button {
    id: button

    property string iconName: ""
    signal iconPicked(string iconName)

    icon.name: iconName.length > 0 ? iconName : "view-list-icons"
    text: i18n("Choose icon…")
    onClicked: iconDialog.open()

    KIconThemes.IconDialog {
        id: iconDialog
        // `iconName` is read-only and only changes when another icon is chosen, so use the
        // dialog's own `accepted`: it also fires when the same icon is chosen again.
        onAccepted: {
            if (iconDialog.iconName.length > 0) {
                button.iconPicked(iconDialog.iconName);
            }
        }
    }
}
