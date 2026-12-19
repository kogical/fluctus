// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: page

    property var cfg_contextMenuSectionOrder: defaultSectionOrder.slice()
    property var cfg_contextMenuDisabledSections: []
    property alias cfg_contextMenuShowSectionHeaders: showSectionHeadersCheck.checked

    readonly property var defaultSectionOrder: [
        "media",
        "recentFiles",
        "jumpLists",
        "taskActions",
        "window",
        "config",
        "close"
    ]

    readonly property var sectionMetadata: ({
        media: {
            title: i18n("Media Controls & Mute"),
            description: i18n("Previous, Play/Pause, Next, Stop (MPRIS2) and audio mute"),
            icon: "media-playback-start"
        },
        recentFiles: {
            title: i18n("Recent Files"),
            description: i18n("Recently opened documents for the app and Forget Recent Files"),
            icon: "document-open-recent"
        },
        jumpLists: {
            title: i18n("App Actions (Jump Lists)"),
            description: i18n("Quick actions provided by the app's desktop entry"),
            icon: "quickopen"
        },
        taskActions: {
            title: i18n("Launch & Pin"),
            description: i18n("Launch, Start New Instance, Dedicated GPU, and Pin to Dock"),
            icon: "pin"
        },
        window: {
            title: i18n("Window Management"),
            description: i18n("Minimize, Maximize, Move to Desktop, Show in Activities, and More"),
            icon: "preferences-system-windows"
        },
        config: {
            title: i18n("Dock & Panel Settings"),
            description: i18n("Configure Fluctus Dock and Show Panel Configuration"),
            icon: "configure"
        },
        close: {
            title: i18n("Close"),
            description: i18n("Close or Close All windows for the app"),
            icon: "window-close"
        }
    })

    property bool syncingModel: false

    readonly property bool isDefaultConfiguration: {
        if (!showSectionHeadersCheck.checked) {
            return false;
        }
        if ((cfg_contextMenuDisabledSections || []).length > 0) {
            return false;
        }
        const cur = normalizedOrder(cfg_contextMenuSectionOrder);
        if (cur.length !== defaultSectionOrder.length) {
            return false;
        }
        for (let i = 0; i < cur.length; ++i) {
            if (cur[i] !== defaultSectionOrder[i]) {
                return false;
            }
        }
        return true;
    }

    function normalizedOrder(rawOrder) {
        const result = [];
        const seen = {};
        const src = rawOrder && rawOrder.length > 0 ? rawOrder : defaultSectionOrder;
        for (let i = 0; i < src.length; ++i) {
            const id = String(src[i]);
            if (sectionMetadata[id] && !seen[id]) {
                seen[id] = true;
                result.push(id);
            }
        }
        for (let i = 0; i < defaultSectionOrder.length; ++i) {
            const id = defaultSectionOrder[i];
            if (!seen[id]) {
                seen[id] = true;
                result.push(id);
            }
        }
        return result;
    }

    function syncModelFromConfig() {
        syncingModel = true;
        const order = normalizedOrder(cfg_contextMenuSectionOrder);
        const disabledMap = {};
        const disabled = cfg_contextMenuDisabledSections || [];
        for (let i = 0; i < disabled.length; ++i) {
            disabledMap[String(disabled[i])] = true;
        }

        sectionsModel.clear();
        for (let i = 0; i < order.length; ++i) {
            const id = order[i];
            const meta = sectionMetadata[id];
            sectionsModel.append({
                sectionId: id,
                title: meta.title,
                description: meta.description,
                iconName: meta.icon,
                sectionEnabled: !disabledMap[id]
            });
        }
        syncingModel = false;
    }

    function commitModelToConfig() {
        if (syncingModel) {
            return;
        }
        const nextOrder = [];
        const nextDisabled = [];
        for (let i = 0; i < sectionsModel.count; ++i) {
            const row = sectionsModel.get(i);
            nextOrder.push(row.sectionId);
            if (!row.sectionEnabled) {
                nextDisabled.push(row.sectionId);
            }
        }
        syncingModel = true;
        cfg_contextMenuSectionOrder = nextOrder;
        cfg_contextMenuDisabledSections = nextDisabled;
        syncingModel = false;
    }

    function moveSection(fromIndex, toIndex) {
        if (fromIndex < 0 || toIndex < 0
                || fromIndex >= sectionsModel.count
                || toIndex >= sectionsModel.count
                || fromIndex === toIndex) {
            return;
        }
        sectionsModel.move(fromIndex, toIndex, 1);
        commitModelToConfig();
    }

    function setSectionEnabled(index, isEnabled) {
        if (index < 0 || index >= sectionsModel.count) {
            return;
        }
        sectionsModel.setProperty(index, "sectionEnabled", isEnabled);
        commitModelToConfig();
    }

    function resetToDefault() {
        cfg_contextMenuSectionOrder = defaultSectionOrder.slice();
        cfg_contextMenuDisabledSections = [];
        showSectionHeadersCheck.checked = true;
        syncModelFromConfig();
    }

    onCfg_contextMenuSectionOrderChanged: {
        if (!syncingModel) {
            syncModelFromConfig();
        }
    }

    onCfg_contextMenuDisabledSectionsChanged: {
        if (!syncingModel) {
            syncModelFromConfig();
        }
    }

    Component.onCompleted: syncModelFromConfig()

    ListModel {
        id: sectionsModel
    }

    ColumnLayout {
        width: parent.width
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Choose which sections appear in the right-click task menu and drag or use the arrows to reorder them. Empty sections are hidden automatically.")
                wrapMode: Text.WordWrap
                opacity: 0.78
            }

            QQC2.Button {
                icon.name: "edit-undo"
                text: i18n("Reset Defaults")
                enabled: !page.isDefaultConfiguration
                onClicked: page.resetToDefault()
            }
        }

        QQC2.CheckBox {
            id: showSectionHeadersCheck
            text: i18n("Show section header labels")
        }

        QQC2.Frame {
            Layout.fillWidth: true
            padding: 1

            contentItem: ListView {
                id: sectionsListView
                implicitWidth: parent ? parent.width : 300
                implicitHeight: contentHeight
                height: contentHeight
                interactive: false
                clip: true
                model: sectionsModel

                moveDisplaced: Transition {
                    YAnimator {
                        duration: Kirigami.Units.shortDuration
                        easing.type: Easing.InOutQuad
                    }
                }

                // Kirigami.ListItemDragHandle requires (1) `listItem` to be a child of the
                // ListView delegate (since it reparents `listItem` while dragging) and (2)
                // the delegate to use context `index`/`model` rather than `required property`
                // so `ListItemDragHandle.qml` can read the delegate context's `index`.
                delegate: Item {
                    id: delegateWrapper

                    width: sectionsListView.width
                    height: rowDelegate.implicitHeight

                    QQC2.ItemDelegate {
                        id: rowDelegate
                        width: delegateWrapper.width
                        height: delegateWrapper.height
                        hoverEnabled: false
                        down: false

                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.ListItemDragHandle {
                                listItem: rowDelegate
                                listView: sectionsListView
                                onMoveRequested: function(oldIndex, newIndex) {
                                    page.moveSection(oldIndex, newIndex);
                                }
                            }

                            QQC2.CheckBox {
                                checked: model.sectionEnabled
                                onToggled: page.setSectionEnabled(index, checked)
                            }

                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                                source: model.iconName
                                opacity: model.sectionEnabled ? 1.0 : 0.45
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                opacity: model.sectionEnabled ? 1.0 : 0.5

                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: model.title
                                    elide: Text.ElideRight
                                }

                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: model.description
                                    font: Kirigami.Theme.smallFont
                                    opacity: 0.72
                                    wrapMode: Text.WordWrap
                                }
                            }

                            QQC2.ToolButton {
                                icon.name: "arrow-up"
                                display: QQC2.AbstractButton.IconOnly
                                enabled: index > 0
                                QQC2.ToolTip.visible: hovered
                                QQC2.ToolTip.text: i18n("Move Up")
                                onClicked: page.moveSection(index, index - 1)
                            }

                            QQC2.ToolButton {
                                icon.name: "arrow-down"
                                display: QQC2.AbstractButton.IconOnly
                                enabled: index < sectionsModel.count - 1
                                QQC2.ToolTip.visible: hovered
                                QQC2.ToolTip.text: i18n("Move Down")
                                onClicked: page.moveSection(index, index + 1)
                            }
                        }
                    }
                }
            }
        }
    }
}
