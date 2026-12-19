// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// General page: what the widget shows (card, list or both by turns), how a card is laid out,
// and how the panel strip behaves.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: page

    property alias cfg_mode: modeCombo.currentIndex
    property alias cfg_cardLayout: layoutCombo.currentIndex
    property alias cfg_showOtherApps: otherAppsCheck.checked
    property alias cfg_panelWheel: wheelCombo.currentIndex
    property alias cfg_panelEmpty: emptyCombo.currentIndex

    readonly property var modeDescriptions: [
        i18n("One source playing: a card for it, with the paused ones as chips to switch to. Two or more playing, or several paused: a list of all of them."),
        i18n("Always a card for the source that started playing last, or the one you picked."),
        i18n("Always a list of every source.")
    ]
    readonly property var layoutDescriptions: [
        i18n("Fits the widget's shape: the cover above on tall widgets, to the left on wide ones, a slim bar when very wide, and just the cover with play/pause when small."),
        i18n("The cover above everything else, whatever the shape."),
        i18n("The cover on the left, everything else on the right.")
    ]

    Kirigami.FormLayout {
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("What to Show")
        }

        QQC2.ComboBox {
            id: modeCombo
            Kirigami.FormData.label: i18n("Show:")
            model: [i18n("Automatic"), i18n("Best source only"), i18n("List only")]
        }

        ConfigHint {
            text: page.modeDescriptions[Math.max(0, modeCombo.currentIndex)]
        }

        QQC2.ComboBox {
            id: layoutCombo
            Kirigami.FormData.label: i18n("Card layout:")
            model: [i18n("Automatic"), i18n("Single column"), i18n("Cover on the left")]
        }

        ConfigHint {
            text: page.layoutDescriptions[Math.max(0, layoutCombo.currentIndex)]
        }

        QQC2.CheckBox {
            id: otherAppsCheck
            Kirigami.FormData.label: i18n("Volume:")
            text: i18n("Other apps making sound")
        }

        ConfigHint {
            text: i18n("Adds a volume slider to the list for apps that play sound without being a media player, like games and calls. Volume sliders for media sources are blocks on the Layout page.")
        }

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("In a Panel")
        }

        QQC2.ComboBox {
            id: wheelCombo
            Kirigami.FormData.label: i18n("Mouse wheel:")
            model: [i18n("Changes volume"), i18n("Seeks"), i18n("Does nothing")]
        }

        QQC2.ComboBox {
            id: emptyCombo
            Kirigami.FormData.label: i18n("Nothing playing:")
            model: [i18n("Hide the widget"), i18n("Show a placeholder")]
        }

        ConfigHint {
            text: i18n("Middle-click plays or pauses. In Edit Mode the widget always shows, so you can still find it.")
        }
    }
}
