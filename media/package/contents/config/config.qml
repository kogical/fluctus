// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import org.kde.plasma.configuration

ConfigModel {
    ConfigCategory {
        name: i18n("Presets")
        icon: "games-config-theme"
        source: "ConfigPresets.qml"
    }
    ConfigCategory {
        name: i18n("Appearance")
        icon: "preferences-desktop-theme"
        source: "ConfigAppearance.qml"
    }
    ConfigCategory {
        name: i18n("Layout")
        icon: "view-list-details"
        source: "ConfigLayout.qml"
    }
    ConfigCategory {
        name: i18n("Sources")
        icon: "applications-multimedia"
        source: "ConfigSources.qml"
    }
}
