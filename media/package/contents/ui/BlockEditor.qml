// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// One block list (card, list row or panel strip): a check box per block to show or hide it, and
// a drag handle and arrows to reorder. Same list as Fluctus Dock's Context Menu page. Works on a
// spec string ("cover,title,-album") and reports every change as a new one.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

ColumnLayout {
    id: editor

    /// 0 = card, 1 = list row, 2 = panel strip.
    property int blockSet: 0
    property string spec: ""
    /// id → {title, description, icon}
    property var metadata: ({})

    signal edited(string spec)

    readonly property string preset: Plasmoid.matchingPreset(blockSet, spec)

    property bool syncing: false
    /// The spec this list last sent: when it comes back as `spec`, the rows already match, and
    /// rebuilding them would cancel a drag in progress.
    property string lastEdited: ""

    spacing: Kirigami.Units.largeSpacing

    function sync() {
        syncing = true;
        blocksModel.clear();
        const blocks = Plasmoid.blocks(spec, blockSet);
        for (let i = 0; i < blocks.length; ++i) {
            const meta = metadata[blocks[i].id] || { title: blocks[i].id, description: "", icon: "" };
            blocksModel.append({
                blockId: blocks[i].id,
                title: meta.title,
                description: meta.description,
                iconName: meta.icon,
                blockVisible: blocks[i].visible
            });
        }
        syncing = false;
    }

    function commit() {
        if (syncing) {
            return;
        }
        const list = [];
        for (let i = 0; i < blocksModel.count; ++i) {
            const row = blocksModel.get(i);
            list.push({ id: row.blockId, visible: row.blockVisible });
        }
        lastEdited = Plasmoid.formatBlocks(list);
        edited(lastEdited);
    }

    function move(from, to) {
        if (from < 0 || to < 0 || from >= blocksModel.count || to >= blocksModel.count || from === to) {
            return;
        }
        blocksModel.move(from, to, 1);
        commit();
    }

    onSpecChanged: {
        if (spec !== lastEdited) {
            sync();
        }
    }
    onBlockSetChanged: sync()
    Component.onCompleted: sync()

    ListModel {
        id: blocksModel
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        QQC2.Label {
            text: i18n("Preset:")
        }
        Repeater {
            model: [
                { id: "full", name: i18n("Full") },
                { id: "compact", name: i18n("Compact") },
                { id: "text", name: i18n("Text only") }
            ]
            QQC2.Button {
                required property var modelData
                text: modelData.name
                checkable: true
                checked: editor.preset === modelData.id
                onClicked: editor.edited(Plasmoid.presetBlocks(editor.blockSet, modelData.id))
            }
        }
        QQC2.Label {
            visible: editor.preset.length === 0
            text: i18n("Custom")
            opacity: 0.7
        }
        Item {
            Layout.fillWidth: true
        }
        QQC2.Button {
            icon.name: "edit-undo"
            text: i18n("Reset")
            // The first preset is each list's default.
            enabled: editor.spec !== Plasmoid.presetBlocks(editor.blockSet, "")
            onClicked: editor.edited(Plasmoid.presetBlocks(editor.blockSet, ""))
        }
    }

    QQC2.Frame {
        Layout.fillWidth: true
        padding: 1

        contentItem: ListView {
            id: blocksList
            implicitHeight: contentHeight
            interactive: false
            clip: true
            model: blocksModel

            moveDisplaced: Transition {
                YAnimator {
                    duration: Kirigami.Units.shortDuration
                    easing.type: Easing.InOutQuad
                }
            }

            // Kirigami.ListItemDragHandle reparents `listItem` while dragging and reads the
            // delegate context's `index`, so the row sits in a wrapper and uses context properties.
            delegate: Item {
                id: wrapper
                width: blocksList.width
                height: rowDelegate.implicitHeight

                QQC2.ItemDelegate {
                    id: rowDelegate
                    width: wrapper.width
                    height: wrapper.height
                    hoverEnabled: false
                    down: false

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing

                        Kirigami.ListItemDragHandle {
                            listItem: rowDelegate
                            listView: blocksList
                            onMoveRequested: (oldIndex, newIndex) => editor.move(oldIndex, newIndex)
                        }

                        QQC2.CheckBox {
                            checked: model.blockVisible
                            onToggled: {
                                blocksModel.setProperty(index, "blockVisible", checked);
                                editor.commit();
                            }
                        }

                        Kirigami.Icon {
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                            source: model.iconName
                            opacity: model.blockVisible ? 1 : 0.45
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            opacity: model.blockVisible ? 1 : 0.5

                            QQC2.Label {
                                Layout.fillWidth: true
                                text: model.title
                                elide: Text.ElideRight
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: model.description
                                font: Kirigami.Theme.smallFont
                                opacity: 0.72
                                wrapMode: Text.WordWrap
                            }
                        }

                        QQC2.ToolButton {
                            icon.name: "arrow-up"
                            display: QQC2.AbstractButton.IconOnly
                            text: i18n("Move Up")
                            enabled: index > 0
                            QQC2.ToolTip.visible: hovered
                            QQC2.ToolTip.text: text
                            onClicked: editor.move(index, index - 1)
                        }

                        QQC2.ToolButton {
                            icon.name: "arrow-down"
                            display: QQC2.AbstractButton.IconOnly
                            text: i18n("Move Down")
                            enabled: index < blocksModel.count - 1
                            QQC2.ToolTip.visible: hovered
                            QQC2.ToolTip.text: text
                            onClicked: editor.move(index, index + 1)
                        }
                    }
                }
            }
        }
    }
}
