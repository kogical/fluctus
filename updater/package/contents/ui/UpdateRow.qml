// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Single pending update row in the Fluctus list aesthetic: no box around the row — a round
// glyph platter, crisp title + version delta, optional CVE pill, live per-package install status
// animations (Queued / Downloading / Installing / Installed), and an inset hairline divider.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: row

    required property int index
    required property string title
    required property string versionDelta
    required property int source
    required property string sourceLabel
    required property int collapsedCount
    required property int cveSeverity
    required property string cveSeverityLabel
    required property var cveIds
    required property bool isSecurityFix
    required property bool isVip
    required property int installState
    required property string installStateLabel

    property var packLabels: ({})
    property bool showSeparator: true
    property real fontSize: Kirigami.Theme.defaultFont.pixelSize

    readonly property bool dark: Style.isDark(Kirigami.Theme.textColor)
    readonly property real platterSize: Math.round(fontSize * 2.15)
    readonly property bool isQueued: installState === 1
    readonly property bool isDownloading: installState === 2
    readonly property bool isInstalling: installState === 3
    readonly property bool isInstalled: installState === 4
    readonly property bool isLiveUpdating: installState > 0

    readonly property color downloadAccent: dark ? "#40c4ff" : "#007aff"
    readonly property color installAccent: dark ? "#64d2ff" : "#0a84ff"
    readonly property color doneAccent: dark ? "#30d158" : "#28b14c"

    readonly property color stateAccent: {
        if (isInstalled) {
            return doneAccent;
        }
        if (isInstalling) {
            return installAccent;
        }
        if (isDownloading) {
            return downloadAccent;
        }
        if (isSecurityFix) {
            return Style.severityColor(cveSeverity, dark);
        }
        return Kirigami.Theme.textColor;
    }

    readonly property string effectiveStateLabel: {
        if (!isLiveUpdating) {
            return "";
        }
        const keys = ["", "queued", "downloading", "installing", "installed"];
        const key = keys[installState] || "";
        if (key.length > 0 && packLabels && packLabels[key] && String(packLabels[key]).length > 0) {
            return String(packLabels[key]);
        }
        return installStateLabel;
    }

    readonly property string glyphIcon: {
        if (isInstalled) {
            return "object-select-symbolic";
        }
        if (isDownloading) {
            return "download-symbolic";
        }
        if (isSecurityFix) {
            return "security-high-symbolic";
        }
        if (source === 2) {
            return "applications-other-symbolic";
        }
        if (isVip) {
            return "computer-symbolic";
        }
        return "package-x-generic-symbolic";
    }

    implicitHeight: content.implicitHeight + Kirigami.Units.largeSpacing * 1.15

    onInstallStateChanged: {
        if (installState === 4) {
            donePop.restart();
        }
    }

    // Subtle row highlight & clipped liquid sweep when downloading or installing
    Rectangle {
        id: rowBg
        anchors.fill: parent
        anchors.leftMargin: -Kirigami.Units.smallSpacing
        anchors.rightMargin: -Kirigami.Units.smallSpacing
        radius: Kirigami.Units.cornerRadius * 2
        clip: true
        color: {
            if (row.isInstalling) {
                return Style.alpha(row.installAccent, row.dark ? 0.12 : 0.09);
            }
            if (row.isDownloading) {
                return Style.alpha(row.downloadAccent, row.dark ? 0.08 : 0.06);
            }
            return Style.alpha(Kirigami.Theme.textColor, hover.hovered ? 0.07 : 0);
        }
        Behavior on color {
            ColorAnimation { duration: 200 }
        }

        // Subtle sweeping translucent wave across the row while downloading
        Rectangle {
            id: downloadSweep
            visible: row.isDownloading
            width: Math.max(64, rowBg.width * 0.45)
            height: rowBg.height
            y: 0
            x: -width
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.5; color: Style.alpha(row.downloadAccent, row.dark ? 0.16 : 0.12) }
                GradientStop { position: 1.0; color: "transparent" }
            }

            NumberAnimation on x {
                from: -downloadSweep.width
                to: rowBg.width + 8
                duration: 1450
                easing.type: Easing.InOutSine
                loops: Animation.Infinite
                running: row.isDownloading && row.visible
            }
        }
    }

    HoverHandler {
        id: hover
    }

    RowLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: Kirigami.Units.mediumSpacing
        opacity: row.isQueued ? 0.62 : 1.0
        Behavior on opacity { NumberAnimation { duration: 220 } }

        Item {
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: row.platterSize
            implicitHeight: row.platterSize

            Rectangle {
                id: platter
                anchors.fill: parent
                radius: width / 2
                color: {
                    if (row.isInstalled || row.isInstalling || row.isDownloading || row.isSecurityFix) {
                        return Style.alpha(row.stateAccent, row.dark ? 0.22 : 0.16);
                    }
                    return Style.alpha(Kirigami.Theme.textColor, row.dark ? 0.12 : 0.08);
                }
                Behavior on color { ColorAnimation { duration: 220 } }

                SequentialAnimation {
                    id: donePop
                    NumberAnimation { target: platter; property: "scale"; from: 1.0; to: 1.15; duration: 130; easing.type: Easing.OutCubic }
                    NumberAnimation { target: platter; property: "scale"; from: 1.15; to: 1.0; duration: 220; easing.type: Easing.OutBack }
                }

                Kirigami.Icon {
                    id: platterIcon
                    anchors.centerIn: parent
                    width: Math.round(row.platterSize * 0.56)
                    height: width
                    source: row.glyphIcon
                    isMask: true
                    color: (row.isInstalled || row.isInstalling || row.isDownloading || row.isSecurityFix)
                        ? row.stateAccent
                        : Kirigami.Theme.textColor
                    opacity: (row.isInstalled || row.isInstalling || row.isDownloading || row.isSecurityFix) ? 1.0 : 0.85

                    SequentialAnimation on opacity {
                        running: row.isDownloading && row.visible
                        loops: Animation.Infinite
                        NumberAnimation { from: 1.0; to: 0.48; duration: 600; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 0.48; to: 1.0; duration: 600; easing.type: Easing.InOutSine }
                        onRunningChanged: {
                            if (!running) {
                                platterIcon.opacity = (row.isInstalled || row.isInstalling || row.isSecurityFix) ? 1.0 : 0.85;
                            }
                        }
                    }
                }
            }

            // Crisp rotating arc ring around the platter while installing (drawn once, GPU rotated)
            Canvas {
                id: installRing
                anchors.fill: parent
                anchors.margins: -1
                visible: row.isInstalling
                renderStrategy: Canvas.Cooperative
                onVisibleChanged: {
                    if (visible) {
                        requestPaint();
                    }
                }
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.reset();
                    const cx = width / 2;
                    const cy = height / 2;
                    const r = Math.min(cx, cy) - 1.2;
                    ctx.lineWidth = 2.0;
                    ctx.lineCap = "round";
                    ctx.strokeStyle = row.installAccent;
                    ctx.beginPath();
                    ctx.arc(cx, cy, r, -Math.PI * 0.5, Math.PI * 0.45);
                    ctx.stroke();
                }

                RotationAnimation on rotation {
                    from: 0
                    to: 360
                    duration: 1050
                    loops: Animation.Infinite
                    running: row.isInstalling && row.visible
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 2

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    text: row.collapsedCount > 1
                        ? i18n("%1 (%2)", row.title, row.collapsedCount)
                        : row.title
                    font.pixelSize: row.fontSize
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    color: Kirigami.Theme.textColor
                    opacity: row.isInstalled ? 0.68 : 1.0
                    Behavior on opacity { NumberAnimation { duration: 220 } }
                }

                // Live install state indicator (replaces CVE pill while actively updating)
                QQC2.Label {
                    visible: row.isLiveUpdating && row.effectiveStateLabel.length > 0
                    text: row.effectiveStateLabel
                    color: row.isQueued ? Kirigami.Theme.textColor : row.stateAccent
                    opacity: row.isQueued ? 0.5 : 0.92
                    font.pixelSize: Math.max(9, Math.round(row.fontSize * 0.78))
                    font.weight: row.isQueued ? Font.Normal : Font.DemiBold
                }

                Rectangle {
                    visible: row.isSecurityFix && !row.isLiveUpdating
                    radius: height / 2
                    color: Style.alpha(row.stateAccent, row.dark ? 0.24 : 0.16)
                    implicitWidth: cveLabel.implicitWidth + 10
                    implicitHeight: cveLabel.implicitHeight + 4

                    QQC2.Label {
                        id: cveLabel
                        anchors.centerIn: parent
                        text: row.cveIds.length > 0 ? row.cveIds[0] : row.cveSeverityLabel
                        color: row.stateAccent
                        font.pixelSize: Math.max(9, Math.round(row.fontSize * 0.78))
                        font.weight: Font.DemiBold
                        font.features: { "tnum": 1 }
                    }
                }
            }

            QQC2.Label {
                Layout.fillWidth: true
                text: row.versionDelta.length > 0
                    ? row.sourceLabel + "  ·  " + row.versionDelta
                    : row.sourceLabel
                font.pixelSize: Math.max(10, Math.round(row.fontSize * 0.84))
                font.features: { "tnum": 1 }
                elide: Text.ElideRight
                color: Kirigami.Theme.textColor
                opacity: row.isInstalled ? 0.44 : 0.6
                Behavior on opacity { NumberAnimation { duration: 220 } }
            }
        }
    }

    Rectangle {
        visible: row.showSeparator
        anchors.bottom: parent.bottom
        x: row.platterSize + Kirigami.Units.mediumSpacing
        width: parent.width - x
        height: 1
        color: Style.alpha(Kirigami.Theme.textColor, row.dark ? 0.1 : 0.08)
    }
}
