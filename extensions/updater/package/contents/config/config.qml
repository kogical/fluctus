// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import org.kde.plasma.configuration

ConfigModel {
    ConfigCategory {
        name: i18n("Mascot")
        icon: "face-smile"
        source: "ConfigMascot.qml"
    }
    ConfigCategory {
        name: i18n("Appearance")
        icon: "preferences-desktop-theme"
        source: "ConfigAppearance.qml"
    }
    ConfigCategory {
        name: i18n("Behavior")
        icon: "system-software-update"
        source: "ConfigBehavior.qml"
    }
    ConfigCategory {
        name: i18n("Preview")
        icon: "view-preview"
        source: "ConfigPreview.qml"
    }
}
