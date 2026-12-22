// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

// Stacks, as a list and a form. The list holds "Default Settings" and then every stack:
//  - Default Settings: the dock-wide stack settings (`cfg_`), saved with Apply.
//  - A stack: its name, icon and apps (StackEditorPane, saved as they change: the dock can
//    change them too while this is open), then the same settings form. A setting changed there
//    becomes that stack's own (an override), is marked, and can be reset to the default.
//    Overrides wait in `pendingOptions` until Apply calls `saveConfig()`.
// Every setting is an int in a stack (bools 0/1, corners per mille; -1 = the default), so one
// form serves both: `valueOf()` reads what is shown and `setValue()` writes the right place.
KCM.AbstractKCM {
    id: page

    property bool cfg_stackOpenOnHover
    property int cfg_stackOpenAnimation
    property int cfg_stackOpenDurationMs
    property int cfg_stackIconSize
    property int cfg_stackColumns
    property bool cfg_stackRunningDot
    property int cfg_stackTileAnimationMs
    property real cfg_stackCornerSize
    property real cfg_stackCornerCurve
    property bool cfg_stackDigitHints
    property bool cfg_stackDragToCreate

    readonly property var editor: Plasmoid.stackEditor
    readonly property var stackList: Plasmoid.stackListModel
    /// "" is Default Settings.
    property string selectedId: ""
    readonly property bool editingDefaults: selectedId.length === 0
    // The selected stack's `{name, icon, apps, options}`, kept current while it is edited.
    readonly property var selected: {
        void(Plasmoid.stacksRevision);
        return editingDefaults ? ({}) : Plasmoid.stackInfo(selectedId);
    }
    // Every stack, for the list.
    readonly property var stacks: {
        void(Plasmoid.stacksRevision);
        const list = [];
        for (let row = 0; stackList && row < stackList.count; ++row) {
            const id = stackList.stackIdAt(row);
            const info = Plasmoid.stackInfo(id);
            list.push({ id: id, name: info.name || "", icon: info.icon || "" });
        }
        return list;
    }

    // ---- Settings: one value per name, as an int ----

    readonly property var configKeys: ({
        openOnHover: "stackOpenOnHover", openAnimation: "stackOpenAnimation",
        openDurationMs: "stackOpenDurationMs", iconSize: "stackIconSize", columns: "stackColumns",
        runningDot: "stackRunningDot", tileAnimationMs: "stackTileAnimationMs",
        cornerSize: "stackCornerSize", cornerCurve: "stackCornerCurve", digitHints: "stackDigitHints"
    })
    function toInt(name, value) {
        if (typeof value === "boolean") {
            return value ? 1 : 0;
        }
        return Math.round(name.startsWith("corner") ? value * 1000 : value);
    }
    function fromInt(name, value) {
        const current = page["cfg_" + configKeys[name]];
        if (typeof current === "boolean") {
            return value === 1;
        }
        return name.startsWith("corner") ? value / 1000 : value;
    }
    function defaultValue(name) {
        return toInt(name, page["cfg_" + configKeys[name]]);
    }

    // Overrides edited but not applied: `{stackId: {name: value}}`. Plasma enables Apply from
    // `unsavedChanges` and calls `saveConfig()` on Apply and OK; Cancel drops them with the page.
    property var pendingOptions: ({})
    readonly property bool unsavedChanges: Object.keys(pendingOptions).length > 0

    /// The selected stack's override of `name`, or -1.
    function overrideOf(name) {
        const pending = pendingOptions[selectedId];
        if (pending && name in pending) {
            return pending[name];
        }
        const saved = (selected.options || {})[name];
        return saved === undefined ? -1 : saved;
    }
    function isOverridden(name) {
        return !editingDefaults && overrideOf(name) >= 0;
    }
    /// What the form shows for `name`: the default, or the stack's own value.
    function valueOf(name) {
        const own = editingDefaults ? -1 : overrideOf(name);
        return own >= 0 ? own : defaultValue(name);
    }
    /// A change in the form: to the defaults, or to the stack (the default's value clears it).
    function setValue(name, value) {
        if (editingDefaults) {
            page["cfg_" + configKeys[name]] = fromInt(name, value);
        } else {
            editOption(selectedId, name, value === defaultValue(name) ? -1 : value);
        }
    }

    function editOption(stackId, name, value) {
        const saved = Plasmoid.stackInfo(stackId).options || ({});
        const forStack = Object.assign({}, pendingOptions[stackId] || {});
        if (value === (name in saved ? saved[name] : -1)) {
            delete forStack[name];
        } else {
            forStack[name] = value;
        }
        const next = Object.assign({}, pendingOptions);
        if (Object.keys(forStack).length > 0) {
            next[stackId] = forStack;
        } else {
            delete next[stackId];
        }
        pendingOptions = next;
    }
    /// Whether a stack has settings of its own (saved, or pending and not cleared).
    function isCustomized(stackId) {
        void(Plasmoid.stacksRevision);
        const merged = Object.assign({}, Plasmoid.stackInfo(stackId).options || {}, pendingOptions[stackId] || {});
        return Object.values(merged).some(value => value >= 0);
    }

    function saveConfig() {
        for (const stackId in pendingOptions) {
            for (const name in pendingOptions[stackId]) {
                editor.setStackOption(stackId, name, pendingOptions[stackId][name]);
            }
        }
        pendingOptions = ({});
    }

    // Kirigami's FormLayout is as wide as its items ask for, centred; it never stretches. So the
    // wide items ask for what the form column has room for (less the labels), within bounds.
    readonly property real controlWidth: Math.max(Kirigami.Units.gridUnit * 14,
        Math.min(Kirigami.Units.gridUnit * 32, detailScroll.availableWidth - Kirigami.Units.gridUnit * 12))

    readonly property var openingNames: [i18n("Grow out of the tooltip"), i18n("Slide in"), i18n("Genie (experimental)")]
    readonly property var iconSizeNames: [i18n("Small"), i18n("Medium"), i18n("Large"), i18n("Huge")]
    readonly property var columnValues: [0, 2, 3, 4, 5, 6]
    function columnsName(value) {
        return value === 0 ? i18n("Automatic") : i18np("%1 column", "%1 columns", value);
    }
    function msName(value) {
        return value === 0 ? i18n("Instant") : i18n("%1 ms", Math.round(value));
    }

    Component.onCompleted: {
        // "Edit Stack…" on a tile asks for that stack.
        if (Plasmoid.stackToEdit.length > 0) {
            selectedId = Plasmoid.stackToEdit;
            Plasmoid.stackToEdit = "";
        }
    }
    // A deleted stack leaves Default Settings selected.
    onStacksChanged: if (!editingDefaults && !stacks.some(stack => stack.id === selectedId)) {
        selectedId = "";
    }

    // Next to a setting a stack changed: a mark and a reset to the default.
    component OverrideMark: RowLayout {
        required property var names
        visible: !page.editingDefaults && names.some(name => page.isOverridden(name))
        spacing: 0
        QQC2.Label {
            text: i18n("Changed for this stack")
            color: Kirigami.Theme.neutralTextColor
            font: Kirigami.Theme.smallFont
        }
        QQC2.ToolButton {
            icon.name: "edit-reset"
            display: QQC2.AbstractButton.IconOnly
            text: i18n("Use the default")
            QQC2.ToolTip.text: text
            QQC2.ToolTip.visible: hovered
            onClicked: {
                for (const name of names) {
                    page.editOption(page.selectedId, name, -1);
                }
            }
        }
    }

    // One row of the list on the left.
    component SideItem: QQC2.ItemDelegate {
        required property string itemId
        required property string itemName
        required property string itemIcon
        width: ListView.view ? ListView.view.width : implicitWidth
        highlighted: page.selectedId === itemId
        onClicked: page.selectedId = itemId
        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Icon {
                source: itemIcon
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: itemName
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            // A stack with settings of its own.
            Rectangle {
                visible: itemId.length > 0 && page.isCustomized(itemId)
                Layout.preferredWidth: Kirigami.Units.smallSpacing * 2
                Layout.preferredHeight: width
                radius: width / 2
                color: Kirigami.Theme.neutralTextColor
            }
        }
    }

    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- The list ----
        ColumnLayout {
            Layout.fillHeight: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 9
            spacing: 0

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Kirigami.Theme.colorSet: Kirigami.Theme.View
                Kirigami.Theme.inherit: false
                background: Rectangle {
                    color: Kirigami.Theme.backgroundColor
                }

                ListView {
                    model: page.stacks
                    clip: true
                    header: ColumnLayout {
                        width: ListView.view.width
                        spacing: 0
                        SideItem {
                            Layout.fillWidth: true
                            itemId: ""
                            itemName: i18n("Default Settings")
                            itemIcon: "configure"
                        }
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            Layout.topMargin: Kirigami.Units.largeSpacing
                            Layout.leftMargin: Kirigami.Units.largeSpacing
                            Layout.bottomMargin: Kirigami.Units.smallSpacing
                            level: 5
                            opacity: 0.7
                            text: i18n("Stacks")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            Layout.margins: Kirigami.Units.largeSpacing
                            visible: page.stacks.length === 0
                            text: i18n("None yet. A stack groups apps under one icon on the dock.")
                            wrapMode: Text.WordWrap
                            opacity: 0.7
                        }
                    }
                    delegate: SideItem {
                        required property var modelData
                        itemId: modelData.id
                        itemName: modelData.name
                        itemIcon: modelData.icon.length > 0 ? modelData.icon : "view-list-icons"
                    }
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }
            QQC2.Button {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                icon.name: "list-add"
                text: i18n("New Stack…")
                onClicked: {
                    newNameField.text = "";
                    newIconButton.iconName = "";
                    newStackDialog.open();
                    newNameField.forceActiveFocus();
                }
            }
        }

        Kirigami.Separator {
            Layout.fillHeight: true
        }

        // ---- The form ----
        QQC2.ScrollView {
            id: detailScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: detailScroll.availableWidth
                spacing: Kirigami.Units.largeSpacing

                // What the form edits, as the page's title.
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.largeSpacing * 2
                    Layout.bottomMargin: 0
                    spacing: Kirigami.Units.smallSpacing
                    RowLayout {
                        Layout.fillWidth: true
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: page.editingDefaults ? i18n("Default Settings") : (page.selected.name || "")
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        // Clears every setting of this stack's own (with Apply, like the changes).
                        QQC2.Button {
                            visible: !page.editingDefaults
                            enabled: page.isCustomized(page.selectedId)
                            icon.name: "edit-reset"
                            text: i18n("Reset to Defaults")
                            onClicked: {
                                for (const name in page.configKeys) {
                                    page.editOption(page.selectedId, name, -1);
                                }
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        text: page.editingDefaults
                            ? i18n("Every stack uses these, except for what you change in a stack itself.")
                            : i18n("Settings start as the defaults. What you change applies to this stack only and is marked.")
                    }
                }

                Kirigami.FormLayout {
                    id: settingsForm
                    Layout.fillWidth: true
                    // Labels beside the controls even in this narrower column.
                    wideMode: true
                    Layout.rightMargin: Kirigami.Units.gridUnit
                    twinFormLayouts: paneLoader.item ? [paneLoader.item.form] : []

                    Kirigami.Separator {
                        visible: page.editingDefaults
                        Kirigami.FormData.isSection: true
                        Kirigami.FormData.label: i18n("Making Stacks")
                    }

                    QQC2.CheckBox {
                        visible: page.editingDefaults
                        Kirigami.FormData.label: i18n("Drag:")
                        text: i18n("Rest a pinned app on another to make a stack of both")
                        checked: page.cfg_stackDragToCreate
                        onToggled: page.cfg_stackDragToCreate = checked
                    }

                    Kirigami.Separator {
                        Kirigami.FormData.isSection: true
                        Kirigami.FormData.label: i18n("Opening")
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Open:")
                        QQC2.CheckBox {
                            text: i18n("When the pointer rests on the stack")
                            checked: page.valueOf("openOnHover") === 1
                            onToggled: page.setValue("openOnHover", checked ? 1 : 0)
                        }
                        OverrideMark { names: ["openOnHover"] }
                    }
                    ConfigHint {
                        // A wrapped label asks for its one-line width; that would widen the form.
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        text: page.valueOf("openOnHover") === 1 ? i18n("A click opens or closes it too.")
                            : i18n("Click the stack to open it.")
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Animation:")
                        QQC2.ComboBox {
                            model: page.openingNames
                            currentIndex: page.valueOf("openAnimation")
                            onActivated: index => page.setValue("openAnimation", index)
                        }
                        OverrideMark { names: ["openAnimation"] }
                    }
                    Kirigami.InlineMessage {
                        Layout.preferredWidth: page.controlWidth
                        visible: page.valueOf("openAnimation") === 2
                        type: Kirigami.MessageType.Warning
                        text: i18n("The genie is experimental: it's early and unpolished, and it doesn't work with Liquid Glass. A stack opening this way gets a plain background instead.")
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Duration:")
                        Layout.fillWidth: true
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        ConfigSlider {
                            Layout.maximumWidth: -1 // the row caps the width
                            from: 0
                            to: 1000
                            // No step: Breeze would draw a tick every step. Rounded to 10 ms instead.
                            stepSize: 0
                            format: v => page.msName(Math.round(v / 10) * 10)
                            value: page.valueOf("openDurationMs")
                            onMoved: page.setValue("openDurationMs", Math.round(value / 10) * 10)
                        }
                        OverrideMark { names: ["openDurationMs"] }
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Icon size:")
                        QQC2.ComboBox {
                            model: page.iconSizeNames
                            currentIndex: page.valueOf("iconSize")
                            onActivated: index => page.setValue("iconSize", index)
                        }
                        OverrideMark { names: ["iconSize"] }
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Columns:")
                        QQC2.ComboBox {
                            model: page.columnValues.map(value => page.columnsName(value))
                            currentIndex: Math.max(0, page.columnValues.indexOf(page.valueOf("columns")))
                            onActivated: index => page.setValue("columns", page.columnValues[index])
                        }
                        OverrideMark { names: ["columns"] }
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Keyboard:")
                        QQC2.CheckBox {
                            text: i18n("Number the apps when Meta+number opens the stack")
                            checked: page.valueOf("digitHints") === 1
                            onToggled: page.setValue("digitHints", checked ? 1 : 0)
                        }
                        OverrideMark { names: ["digitHints"] }
                    }
                    ConfigHint {
                        // A wrapped label asks for its one-line width; that would widen the form.
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        text: i18n("Press 1 to 9 to open that app, whether or not the numbers are shown.")
                    }

                    Kirigami.Separator {
                        Kirigami.FormData.isSection: true
                        Kirigami.FormData.label: i18n("Tile")
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Corners:")
                        StackShapeEditor {
                            cornerSize: page.valueOf("cornerSize") / 1000
                            cornerCurve: page.valueOf("cornerCurve") / 1000
                            onEdited: (size, curve) => {
                                page.setValue("cornerSize", page.toInt("cornerSize", size));
                                page.setValue("cornerCurve", page.toInt("cornerCurve", curve));
                            }
                        }
                        OverrideMark { names: ["cornerSize", "cornerCurve"] }
                    }
                    RowLayout {
                        Kirigami.FormData.label: i18n("Running apps:")
                        QQC2.CheckBox {
                            text: i18n("Show the running indicator under the stack")
                            checked: page.valueOf("runningDot") === 1
                            onToggled: page.setValue("runningDot", checked ? 1 : 0)
                        }
                        OverrideMark { names: ["runningDot"] }
                    }
                    ConfigHint {
                        // A wrapped label asks for its one-line width; that would widen the form.
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        text: i18n("Running apps also keep their own icon in the dock, like any open window.")
                    }

                    RowLayout {
                        Kirigami.FormData.label: i18n("Drop feedback:")
                        Layout.fillWidth: true
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        ConfigSlider {
                            Layout.maximumWidth: -1 // the row caps the width
                            from: 0
                            to: 1000
                            // No step: Breeze would draw a tick every step. Rounded to 10 ms instead.
                            stepSize: 0
                            format: v => page.msName(Math.round(v / 10) * 10)
                            value: page.valueOf("tileAnimationMs")
                            onMoved: page.setValue("tileAnimationMs", Math.round(value / 10) * 10)
                        }
                        OverrideMark { names: ["tileAnimationMs"] }
                    }
                    ConfigHint {
                        // A wrapped label asks for its one-line width; that would widen the form.
                        Layout.preferredWidth: page.controlWidth
                        Layout.maximumWidth: page.controlWidth
                        text: i18n("How long the stack breathes, bounces or shakes when you drag an app onto it.")
                    }
                }

                // The stack itself, after its settings: the settings sit in the same place for
                // Default Settings and every stack.
                Loader {
                    id: paneLoader
                    Layout.fillWidth: true
                    active: !page.editingDefaults
                    visible: active

                    sourceComponent: StackEditorPane {
                        controlWidth: page.controlWidth
                        editor: page.editor
                        stackId: page.selectedId
                        stackName: page.selected.name || ""
                        stackIcon: page.selected.icon || ""
                        appsModel: Plasmoid.stackAppsModel(page.selectedId)
                        pickerModel: Plasmoid.appPickerModel(page.selectedId)
                        pinned: {
                            void(Plasmoid.stacksRevision);
                            return Plasmoid.isStackPinned(page.selectedId, Plasmoid.configuration.launchers);
                        }
                        onPinRequested: page.editor.requestPin(page.selectedId)
                        onDeleteRequested: {
                            deleteDialog.title = i18n("Delete the stack “%1”?", page.selected.name || "");
                            deleteDialog.open();
                        }
                    }
                }

                Item {
                    implicitHeight: Kirigami.Units.largeSpacing
                }
            }
        }
    }

    Kirigami.Dialog {
        id: newStackDialog
        title: i18n("New Stack")
        standardButtons: Kirigami.Dialog.NoButton
        preferredWidth: Kirigami.Units.gridUnit * 22

        customFooterActions: [
            Kirigami.Action {
                text: i18n("Create")
                icon.name: "list-add"
                enabled: newNameField.text.trim().length > 0
                onTriggered: {
                    // The new stack is pinned at the end of the dock by the applet.
                    const id = page.editor.createStack(newNameField.text, newIconButton.iconName);
                    if (id.length > 0) {
                        page.selectedId = id;
                        newStackDialog.close();
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Cancel")
                icon.name: "dialog-cancel"
                onTriggered: newStackDialog.close()
            }
        ]

        Kirigami.FormLayout {
            QQC2.TextField {
                id: newNameField
                Kirigami.FormData.label: i18n("Name:")
                placeholderText: i18n("For example, Work")
                // Enter creates the stack; accepting the key keeps it from reaching the
                // settings dialog's default OK button.
                function createFromEnter(event) {
                    if (text.trim().length > 0) {
                        newStackDialog.customFooterActions[0].trigger();
                    }
                    event.accepted = true;
                }
                Keys.onReturnPressed: event => createFromEnter(event)
                Keys.onEnterPressed: event => createFromEnter(event)
            }
            StackIconButton {
                id: newIconButton
                Kirigami.FormData.label: i18n("Icon (optional):")
                onIconPicked: name => iconName = name
            }
        }
    }

    Kirigami.PromptDialog {
        id: deleteDialog
        title: i18n("Delete the stack?")
        subtitle: i18n("This removes the stack and its icon from the dock. The apps in it stay installed and are not changed.")
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: i18n("Delete Stack")
                icon.name: "edit-delete"
                onTriggered: {
                    page.editor.deleteStack(page.selectedId);
                    deleteDialog.close();
                }
            }
        ]
    }
}
