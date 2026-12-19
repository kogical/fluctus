// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Sources page: which media apps the widget shows, as one list. Apps appear once they have
// played something while the widget was running, and stay so one can be hidden while it is
// closed; Forget takes it off. Web browsers and KDE Connect are groups: turning one off also
// covers browsers and devices the widget hasn't met yet.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property var cfg_excludedSources: []
    property var cfg_knownSources: []
    property bool cfg_hideKdeConnect
    property bool cfg_hideBrowsers
    property int cfg_pausedTimeout

    readonly property var pausedChoices: [0, 60, 600]

    readonly property var known: {
        const list = [];
        const raw = cfg_knownSources || [];
        for (let i = 0; i < raw.length; ++i) {
            const parts = String(raw[i]).split("|");
            if (parts[0].length > 0) {
                list.push({
                    key: parts[0],
                    name: parts[1] || parts[0],
                    icon: parts[2] || "applications-multimedia",
                    kind: Plasmoid.sourceKind(parts[0])
                });
            }
        }
        list.sort((a, b) => a.name.localeCompare(b.name));
        return list;
    }
    readonly property var apps: known.filter(s => s.kind === "app")
    readonly property var browsers: known.filter(s => s.kind === "browser")

    function isExcluded(key) {
        return (cfg_excludedSources || []).indexOf(key) >= 0;
    }

    function setShown(key, shown) {
        const next = (cfg_excludedSources || []).filter(k => k !== key);
        if (!shown) {
            next.push(key);
        }
        cfg_excludedSources = next;
    }

    function forget(key) {
        cfg_excludedSources = (cfg_excludedSources || []).filter(k => k !== key);
        cfg_knownSources = (cfg_knownSources || []).filter(e => String(e).split("|")[0] !== key);
    }

    // One app: show it or not, and forget it.
    component SourceEntry: RowLayout {
        id: entry
        required property var modelData
        property bool indented: false
        spacing: Kirigami.Units.smallSpacing

        Item {
            visible: entry.indented
            Layout.preferredWidth: Kirigami.Units.gridUnit
        }
        QQC2.CheckBox {
            checked: !page.isExcluded(entry.modelData.key)
            onToggled: page.setShown(entry.modelData.key, checked)
        }
        Kirigami.Icon {
            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
            Layout.preferredHeight: Layout.preferredWidth
            source: entry.modelData.icon
            fallback: "applications-multimedia"
        }
        QQC2.Label {
            Layout.preferredWidth: Kirigami.Units.gridUnit * (entry.indented ? 11 : 12)
            text: entry.modelData.name
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
        QQC2.ToolButton {
            icon.name: "edit-delete-remove"
            text: i18n("Forget")
            display: QQC2.AbstractButton.IconOnly
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: i18n("Forget %1", entry.modelData.name)
            onClicked: page.forget(entry.modelData.key)
        }
    }

    Kirigami.FormLayout {
        QQC2.ComboBox {
            id: pausedCombo
            Kirigami.FormData.label: i18n("Paused apps:")
            model: [i18n("Keep showing them"), i18n("Hide them after a minute"), i18n("Hide them after 10 minutes")]
            currentIndex: Math.max(0, page.pausedChoices.indexOf(page.cfg_pausedTimeout))
            onActivated: page.cfg_pausedTimeout = page.pausedChoices[currentIndex]
        }

        ConfigHint {
            text: pausedCombo.currentIndex === 0
                ? i18n("A paused song stays on the widget, ready to resume.")
                : i18n("Once nothing is playing, the widget shows “Nothing playing”. An app you pinned stays.")
        }

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Media Apps")
        }

        QQC2.Label {
            visible: page.apps.length === 0
            Kirigami.FormData.label: i18n("Show:")
            Layout.maximumWidth: Kirigami.Units.gridUnit * 22
            text: i18n("Apps show up here once they have played something while the widget was running.")
            wrapMode: Text.WordWrap
            opacity: 0.7
        }

        Repeater {
            model: page.apps
            SourceEntry {
                required property int index
                Kirigami.FormData.label: index === 0 ? i18n("Show:") : ""
            }
        }

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Web Browsers")
        }

        QQC2.CheckBox {
            Kirigami.FormData.label: i18n("Show:")
            text: i18n("Videos and music playing in web browsers")
            checked: !page.cfg_hideBrowsers
            onToggled: page.cfg_hideBrowsers = !checked
        }

        Repeater {
            model: page.cfg_hideBrowsers ? [] : page.browsers
            SourceEntry {
                indented: true
            }
        }

        ConfigHint {
            text: i18n("Every tab that plays sound shows up, videos included. Untick a browser to hide just that one.")
        }

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Other Devices")
        }

        QQC2.CheckBox {
            Kirigami.FormData.label: i18n("Show:")
            text: i18n("Phones and computers connected with KDE Connect")
            checked: !page.cfg_hideKdeConnect
            onToggled: page.cfg_hideKdeConnect = !checked
        }

        ConfigHint {
            text: i18n("Music playing on a paired device, with its controls.")
        }
    }
}
