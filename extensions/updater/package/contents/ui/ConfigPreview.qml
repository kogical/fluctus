// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Live Preview page: temporarily overrides the real widget on your desktop/panel so you can
// inspect every mood, CVE alert, scrollable list, and backlog circuit breaker in place.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    readonly property var moodItems: [
        { mood: 0, scenario: "updating",    label: i18n("Updating"),    hint: i18n("Lock active") },
        { mood: 1, scenario: "celebrating", label: i18n("Celebrating"), hint: i18n("Just updated") },
        { mood: 2, scenario: "happy",       label: i18n("Happy"),       hint: i18n("0 pending") },
        { mood: 3, scenario: "curious",     label: i18n("Curious"),     hint: i18n("Small batch") },
        { mood: 4, scenario: "bored",       label: i18n("Bored"),       hint: i18n("Getting stale") },
        { mood: 5, scenario: "sad",         label: i18n("Sad"),         hint: i18n("Neglected") },
        { mood: 6, scenario: "dramatic",    label: i18n("Dramatic"),    hint: i18n("Urgent") }
    ]

    property bool autoCycle: false

    Timer {
        interval: 2400
        repeat: true
        running: page.autoCycle && Plasmoid.previewMode && page.visible
        onTriggered: {
            const next = (Plasmoid.previewMood + 1) % 7;
            Plasmoid.applyPreviewScenario(page.moodItems[next].scenario);
        }
    }

    Connections {
        target: Plasmoid
        function onPreviewChanged() {
            if (!Plasmoid.previewMode) {
                page.autoCycle = false;
            }
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.FormLayout {
            Layout.fillWidth: true

            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Live Widget Preview")
            }

            QQC2.Switch {
                id: previewSwitch
                Kirigami.FormData.label: i18n("Preview mode:")
                text: i18n("Show simulated states on the live widget")
                checked: Plasmoid.previewMode
                onToggled: Plasmoid.previewMode = checked
            }

            ConfigHint {
                text: i18n("While active, the widget on your desktop and panel displays the state you choose below and other settings pages are temporarily locked. Nothing is saved to disk.")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing
            enabled: Plasmoid.previewMode
            opacity: enabled ? 1.0 : 0.48

            Kirigami.Heading {
                level: 4
                text: i18n("Moods")
            }

            GridLayout {
                Layout.fillWidth: true
                columns: Math.max(2, Math.floor(width / (Kirigami.Units.gridUnit * 8.5)))
                columnSpacing: Kirigami.Units.mediumSpacing
                rowSpacing: Kirigami.Units.mediumSpacing

                Repeater {
                    model: page.moodItems

                    delegate: QQC2.ItemDelegate {
                        required property var modelData
                        readonly property bool selected: Plasmoid.previewMode
                            && Plasmoid.previewMood === modelData.mood
                            && !Plasmoid.previewCircuitBreaker
                            && !Plasmoid.previewRebootRequired
                            && Plasmoid.previewCriticalCves === 0
                        readonly property string spriteUrl: Plasmoid.spriteUrlForMood(modelData.mood)

                        Layout.fillWidth: true
                        padding: Kirigami.Units.mediumSpacing
                        onClicked: {
                            page.autoCycle = false;
                            Plasmoid.applyPreviewScenario(modelData.scenario);
                        }

                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius * 1.5
                            color: selected
                                ? Qt.alpha(Kirigami.Theme.highlightColor, 0.18)
                                : (hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.06) : Qt.alpha(Kirigami.Theme.textColor, 0.03))
                            border.width: selected ? 2 : 1
                            border.color: selected
                                ? Kirigami.Theme.highlightColor
                                : Qt.alpha(Kirigami.Theme.textColor, 0.14)
                        }

                        contentItem: ColumnLayout {
                            spacing: 4

                            MascotView {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 44
                                Layout.preferredHeight: 44
                                sourceUrl: spriteUrl
                                animatedSource: Plasmoid.isSpriteAnimatedForMood(modelData.mood)
                                pixelArt: Plasmoid.activeSpritePixelArt
                                animateMotion: false
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: modelData.label
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: modelData.hint
                                font: Kirigami.Theme.smallFont
                                opacity: 0.65
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }

            Kirigami.FormLayout {
                Layout.fillWidth: true

                Kirigami.Separator {
                    Kirigami.FormData.isSection: true
                    Kirigami.FormData.label: i18n("Scenarios & Fine-Tuning")
                }

                Flow {
                    Kirigami.FormData.label: i18n("Quick tests:")
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Button {
                        icon.name: "download-symbolic"
                        text: i18n("Live Package Install")
                        onClicked: {
                            page.autoCycle = false;
                            Plasmoid.replayUpdateAnimation();
                        }
                    }

                    QQC2.Button {
                        icon.name: "system-reboot-symbolic"
                        text: i18n("Reboot Waiting")
                        onClicked: {
                            page.autoCycle = false;
                            Plasmoid.applyPreviewScenario("reboot_waiting");
                        }
                    }

                    QQC2.Button {
                        icon.name: "security-high-symbolic"
                        text: i18n("Critical CVE")
                        onClicked: {
                            page.autoCycle = false;
                            Plasmoid.applyPreviewScenario("critical_cve");
                        }
                    }

                    QQC2.Button {
                        icon.name: "dialog-warning-symbolic"
                        text: i18n("Too Many Updates (247)")
                        onClicked: {
                            page.autoCycle = false;
                            Plasmoid.applyPreviewScenario("circuit_breaker");
                        }
                    }

                    QQC2.Button {
                        icon.name: "dialog-ok-apply"
                        text: i18n("Replay Completion Ripple")
                        onClicked: Plasmoid.triggerCompletionRipple()
                    }

                    QQC2.Button {
                        icon.name: page.autoCycle ? "media-playback-stop" : "media-playback-start"
                        text: page.autoCycle ? i18n("Stop Cycling") : i18n("Cycle All Moods")
                        onClicked: page.autoCycle = !page.autoCycle
                    }
                }

                ConfigSlider {
                    Kirigami.FormData.label: i18n("Pending updates:")
                    from: 0
                    to: 260
                    stepSize: 1
                    value: Plasmoid.previewPendingCount
                    format: function(v) { return i18n("%1 pkgs", Math.round(v)); }
                    onMoved: {
                        page.autoCycle = false;
                        Plasmoid.previewPendingCount = Math.round(value);
                    }
                }

                ConfigSlider {
                    Kirigami.FormData.label: i18n("Critical CVEs:")
                    from: 0
                    to: 5
                    stepSize: 1
                    value: Plasmoid.previewCriticalCves
                    format: function(v) { return String(Math.round(v)); }
                    onMoved: {
                        page.autoCycle = false;
                        Plasmoid.previewCriticalCves = Math.round(value);
                    }
                }
            }
        }
    }
}
