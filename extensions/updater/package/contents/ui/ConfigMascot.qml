// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Mascot page: pick a built-in companion or import custom .zip / folder packs
// (SVG, PNG, GIF, or animated WebP sprites + custom quips and optional headlines).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property string cfg_mascotPackId
    property string importStatusText: ""
    property string importStatusKind: "none" // "positive" | "warning" | "error"

    function handleImportResult(res, fallbackError) {
        if (!res.ok) {
            page.importStatusKind = "error";
            page.importStatusText = res.error || fallbackError;
            return;
        }

        page.cfg_mascotPackId = res.packId;
        const label = (res.packName && res.packName.length > 0) ? res.packName : res.packId;
        const warnings = res.warnings || [];
        if (warnings.length > 0) {
            page.importStatusKind = "warning";
            page.importStatusText = i18n(
                "Imported “%1”, but some sprites use formats your system cannot display and won't show:\n• %2\n\nConvert them to WebP, PNG, SVG, or GIF (or install the matching Qt image format plugin).",
                label,
                warnings.join("\n• ")
            );
        } else {
            page.importStatusKind = "positive";
            page.importStatusText = i18n("Imported “%1”. Press Apply to switch to it.", label);
        }
    }

    FileDialog {
        id: zipDialog
        title: i18n("Import Mascot Pack (.zip)")
        nameFilters: [i18n("Mascot pack archives (*.zip)")]
        onAccepted: page.handleImportResult(
            Plasmoid.importPack(selectedFile),
            i18n("Could not import the selected archive.")
        )
    }

    FolderDialog {
        id: folderDialog
        title: i18n("Import Mascot Pack Folder")
        onAccepted: page.handleImportResult(
            Plasmoid.importPack(selectedFolder),
            i18n("Could not import the selected folder.")
        )
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        PreviewLockBanner {}

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing
            enabled: !Plasmoid.previewMode
            opacity: enabled ? 1.0 : 0.45

            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: i18n("Pick a companion to react to your update hygiene. Built-in packs include SVG and animated WebP companions; imported packs can mix and match formats per state along with custom messages.")
            }

            GridLayout {
                Layout.fillWidth: true
                columns: Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 15)))
                columnSpacing: Kirigami.Units.largeSpacing
                rowSpacing: Kirigami.Units.largeSpacing

                Repeater {
                    model: Plasmoid.availablePacks

                    delegate: QQC2.ItemDelegate {
                        required property var modelData
                        readonly property bool selected: page.cfg_mascotPackId === modelData.id
                        readonly property bool active: Plasmoid.activePackId === modelData.id

                        Layout.fillWidth: true
                        highlighted: selected
                        padding: Kirigami.Units.largeSpacing
                        onClicked: page.cfg_mascotPackId = modelData.id

                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius * 2
                            color: selected
                                ? Qt.alpha(Kirigami.Theme.highlightColor, 0.16)
                                : (hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.06) : Qt.alpha(Kirigami.Theme.textColor, 0.03))
                            border.width: selected ? 2 : 1
                            border.color: selected
                                ? Kirigami.Theme.highlightColor
                                : Qt.alpha(Kirigami.Theme.textColor, 0.14)
                        }

                        contentItem: ColumnLayout {
                            spacing: Kirigami.Units.smallSpacing

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Kirigami.Units.mediumSpacing

                                MascotView {
                                    Layout.preferredWidth: 48
                                    Layout.preferredHeight: 48
                                    sourceUrl: modelData.previewUrl
                                    animatedSource: !!modelData.previewAnimated
                                    pixelArt: modelData.pixelArt
                                    animateMotion: false
                                }

                                MascotView {
                                    Layout.preferredWidth: 48
                                    Layout.preferredHeight: 48
                                    sourceUrl: modelData.sadPreviewUrl
                                    animatedSource: !!modelData.sadPreviewAnimated
                                    pixelArt: modelData.pixelArt
                                    animateMotion: false
                                }

                                Item { Layout.fillWidth: true }

                                QQC2.ToolButton {
                                    visible: (modelData.warnings || []).length > 0
                                    flat: true
                                    icon.name: "dialog-warning-symbolic"
                                    icon.color: Kirigami.Theme.neutralTextColor
                                    display: QQC2.AbstractButton.IconOnly
                                    QQC2.ToolTip.text: i18n(
                                        "Some sprites in this pack cannot be displayed on this system:\n• %1",
                                        (modelData.warnings || []).join("\n• ")
                                    )
                                    QQC2.ToolTip.visible: hovered
                                    onClicked: {
                                        page.importStatusKind = "warning";
                                        page.importStatusText = i18n(
                                            "“%1” has sprites your system cannot display (they won't show):\n• %2",
                                            modelData.name,
                                            (modelData.warnings || []).join("\n• ")
                                        );
                                    }
                                }

                                Kirigami.Icon {
                                    visible: active
                                    implicitWidth: Kirigami.Units.iconSizes.small
                                    implicitHeight: implicitWidth
                                    source: "checkmark"
                                    color: Kirigami.Theme.highlightColor
                                }

                                QQC2.ToolButton {
                                    visible: !modelData.isBuiltIn
                                    flat: true
                                    icon.name: "edit-delete-symbolic"
                                    display: QQC2.AbstractButton.IconOnly
                                    QQC2.ToolTip.text: i18n("Remove custom pack")
                                    QQC2.ToolTip.visible: hovered
                                    onClicked: {
                                        if (Plasmoid.removePack(modelData.id) && page.cfg_mascotPackId === modelData.id) {
                                            page.cfg_mascotPackId = "cat";
                                        }
                                    }
                                }
                            }

                            Kirigami.Heading {
                                level: 4
                                Layout.fillWidth: true
                                text: modelData.author.length > 0
                                    ? i18n("%1 · %2", modelData.name, modelData.author)
                                    : modelData.name
                                elide: Text.ElideRight
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                text: modelData.description.length > 0
                                    ? modelData.description
                                    : i18np("%1 mood sprite", "%1 mood sprites", modelData.spriteCount)
                                font: Kirigami.Theme.smallFont
                                opacity: 0.75
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }

            Kirigami.FormLayout {
                Layout.fillWidth: true

                Kirigami.Separator {
                    Kirigami.FormData.isSection: true
                    Kirigami.FormData.label: i18n("Custom Packs")
                }

                RowLayout {
                    Kirigami.FormData.label: i18n("Import:")
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Button {
                        icon.name: "archive-insert"
                        text: i18n("From .zip…")
                        onClicked: zipDialog.open()
                    }

                    QQC2.Button {
                        icon.name: "folder-open"
                        text: i18n("From Folder…")
                        onClicked: folderDialog.open()
                    }

                    QQC2.Button {
                        icon.name: "view-refresh"
                        text: i18n("Reload")
                        onClicked: Plasmoid.reloadPacks()
                    }
                }

                ConfigHint {
                    text: i18n("A pack is a folder or .zip with a pack.json mapping each state to an image (you can mix and match SVG, PNG, static/animated WebP, GIF, AVIF, etc.), plus custom quips, headlines, colors, and labels. Installed packs live in %1.", Plasmoid.userPacksDir)
                }
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: page.importStatusText.length > 0
                showCloseButton: true
                type: page.importStatusKind === "error"
                    ? Kirigami.MessageType.Error
                    : (page.importStatusKind === "warning"
                        ? Kirigami.MessageType.Warning
                        : Kirigami.MessageType.Positive)
                text: page.importStatusText
            }
        }
    }
}
