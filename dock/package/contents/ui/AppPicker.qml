// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A searchable list of installed apps. No Fluctus imports, so a desktop widget can reuse it. The
// model needs the roles `display` (name), `decoration` (icon name), `storageId`, `subtitle` and
// `alreadyAdded`, plus a writable `filterText` (AppPickerModel). Choosing an app is a signal: the
// host decides what it does, and the list stays as it is so several apps can be picked in a row.
ColumnLayout {
    id: picker

    required property var model
    /// An app that is not `alreadyAdded` was activated.
    signal appChosen(string storageId)

    function focusSearch() {
        searchField.forceActiveFocus();
    }

    spacing: Kirigami.Units.smallSpacing

    Kirigami.SearchField {
        id: searchField
        Layout.fillWidth: true
        onTextChanged: if (picker.model) picker.model.filterText = text
        Component.onDestruction: if (picker.model) picker.model.filterText = ""
    }

    QQC2.ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: Kirigami.Units.gridUnit * 14

        ListView {
            id: list
            clip: true
            model: picker.model
            reuseItems: true

            delegate: QQC2.ItemDelegate {
                id: row

                required property string display
                required property var decoration
                required property string storageId
                required property string subtitle
                required property bool alreadyAdded

                width: ListView.view.width
                enabled: !alreadyAdded
                onClicked: picker.appChosen(storageId)

                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing

                    Kirigami.Icon {
                        source: row.decoration
                        fallback: "application-x-executable"
                        Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                        Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: row.display
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: row.subtitle
                            elide: Text.ElideRight
                            font: Kirigami.Theme.smallFont
                            opacity: 0.7
                            textFormat: Text.PlainText
                        }
                    }
                    Kirigami.Icon {
                        visible: row.alreadyAdded
                        source: "checkmark"
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    }
                }
            }

            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: list.count === 0
                text: i18n("No matching apps")
            }
        }
    }
}
