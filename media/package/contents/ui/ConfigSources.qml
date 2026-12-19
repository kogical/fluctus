// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Sources page: which media apps the widget shows. Every app it has seen stays on the list, so
// one can be hidden while it is closed; Forget takes it off.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: page

    property var cfg_excludedSources: []
    property var cfg_knownSources: []
    property alias cfg_hideKdeConnect: kdeConnectCheck.checked
    property alias cfg_hideBrowsers: browsersCheck.checked

    readonly property var known: {
        const list = [];
        const raw = cfg_knownSources || [];
        for (let i = 0; i < raw.length; ++i) {
            const parts = String(raw[i]).split("|");
            if (parts[0].length > 0) {
                list.push({ key: parts[0], name: parts[1] || parts[0], icon: parts[2] || "applications-multimedia" });
            }
        }
        list.sort((a, b) => a.name.localeCompare(b.name));
        return list;
    }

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

    Kirigami.FormLayout {
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Kinds of Source")
        }

        QQC2.CheckBox {
            id: kdeConnectCheck
            Kirigami.FormData.label: i18n("Hide:")
            text: i18n("Phones and computers via KDE Connect")
        }

        QQC2.CheckBox {
            id: browsersCheck
            text: i18n("Web browsers")
        }

        ConfigHint {
            text: i18n("Browsers show every tab that plays sound, videos included.")
        }

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Apps")
        }

        QQC2.Label {
            visible: page.known.length === 0
            Layout.maximumWidth: Kirigami.Units.gridUnit * 22
            text: i18n("Apps show up here once they have played something.")
            wrapMode: Text.WordWrap
            opacity: 0.7
        }

        Repeater {
            model: page.known
            RowLayout {
                required property var modelData
                required property int index
                Kirigami.FormData.label: index === 0 ? i18n("Show:") : ""
                spacing: Kirigami.Units.smallSpacing

                QQC2.CheckBox {
                    checked: !page.isExcluded(modelData.key)
                    onToggled: page.setShown(modelData.key, checked)
                }
                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Layout.preferredWidth
                    source: modelData.icon
                    fallback: "applications-multimedia"
                }
                QQC2.Label {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                    text: modelData.name
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                QQC2.ToolButton {
                    icon.name: "edit-delete-remove"
                    text: i18n("Forget")
                    display: QQC2.AbstractButton.IconOnly
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: i18n("Forget this app")
                    onClicked: page.forget(modelData.key)
                }
            }
        }
    }
}
