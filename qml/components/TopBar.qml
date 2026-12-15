import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property bool compact: false
    property bool medium: false
    property string currentPage: "workbench"
    property int contentLeftMargin: compact ? 12 : 20

    signal navigate(string page)
    signal newProjectRequested()
    signal openProjectRequested()
    signal saveProjectRequested()
    signal saveProjectAsRequested()
    signal loadExampleRequested(string id)
    signal renameRequested(string name)
    signal flashRequested()
    signal helpRequested()
    signal settingsRequested()

    readonly property bool expanded: !compact && !medium
    readonly property var navItems: [
        { page: "workbench", label: qsTr("nav.workbench"), icon: "view_in_ar" },
        { page: "firmware", label: qsTr("nav.firmware"), icon: "memory" },
        { page: "monitor", label: qsTr("nav.monitor"), icon: "monitoring" },
        { page: "library", label: qsTr("nav.library"), icon: "category" }
    ]

    implicitHeight: compact ? 56 : 64
    height: compact ? 56 : 64
    color: Theme.colors.bg

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.colors.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: root.contentLeftMargin
        anchors.rightMargin: root.contentLeftMargin
        spacing: root.compact ? 8 : 14

        // Brand ------------------------------------------------------------
        Item {
            id: brand
            Layout.preferredWidth: brandRow.implicitWidth
            Layout.preferredHeight: parent.height
            implicitWidth: brandRow.implicitWidth

            Row {
                id: brandRow
                anchors.verticalCenter: parent.verticalCenter
                spacing: 9

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: "qrc:/resources/icons/swmcu-mark.png"
                    sourceSize.width: 64
                    sourceSize.height: 64
                    width: root.compact ? 30 : 34
                    height: width
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Text {
                    visible: !root.compact || root.width >= 430
                    anchors.verticalCenter: parent.verticalCenter
                    text: "swmcu"
                    color: Theme.colors.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: root.compact ? 19 : 21
                    font.weight: Font.Bold
                    font.letterSpacing: -0.4
                }
                Rectangle {
                    visible: root.expanded
                    anchors.verticalCenter: parent.verticalCenter
                    width: labText.implicitWidth + 12
                    height: 20
                    radius: 6
                    color: Theme.colors.accentSoft
                    Text {
                        id: labText
                        anchors.centerIn: parent
                        text: "LAB"
                        color: Theme.colors.accent
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        font.letterSpacing: 1.0
                    }
                }
            }

            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.navigate("workbench") }
        }

        // Page navigation --------------------------------------------------
        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: navRow.implicitWidth + 8
            Layout.preferredHeight: 40
            radius: 12
            color: Theme.colors.surfaceAlt
            border.width: 1
            border.color: Theme.colors.border

            Row {
                id: navRow
                anchors.centerIn: parent
                spacing: 2

                Repeater {
                    model: root.navItems
                    delegate: Rectangle {
                        id: navItem
                        required property var modelData
                        readonly property bool active: root.currentPage === modelData.page
                        width: root.expanded ? navContent.implicitWidth + 24 : 36
                        height: 34
                        radius: 9
                        color: active ? Theme.colors.surfaceElevated
                                      : (navHover.hovered ? Theme.colors.surfaceHover : "transparent")
                        border.width: active ? 1 : 0
                        border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.38)
                                             : "transparent"

                        Row {
                            id: navContent
                            anchors.centerIn: parent
                            spacing: 6
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: navItem.modelData.icon
                                size: 17
                                color: navItem.active ? Theme.colors.accent : Theme.colors.textSecondary
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: root.expanded
                                text: navItem.modelData.label
                                color: navItem.active ? Theme.colors.text : Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 13
                                font.weight: navItem.active ? Font.DemiBold : Font.Medium
                            }
                        }

                        ToolTip.visible: navHover.hovered && !root.expanded
                        ToolTip.text: navItem.modelData.label
                        ToolTip.delay: 450
                        HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: root.navigate(navItem.modelData.page) }
                    }
                }
            }
        }

        // Project chip -----------------------------------------------------
        Rectangle {
            id: projectChip
            Layout.fillWidth: root.expanded || root.compact
            Layout.maximumWidth: root.expanded ? 280 : (root.compact ? 999 : 190)
            Layout.minimumWidth: root.compact ? 70 : 120
            Layout.preferredHeight: 38
            radius: 11
            color: chipHover.hovered || projectPopup.opened ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt
            border.width: 1
            border.color: Theme.colors.border
            clip: true

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.compact ? 8 : 11
                anchors.rightMargin: 8
                spacing: 7

                Icon {
                    visible: !root.compact || root.width >= 390
                    name: root.expanded ? "folder_open" : "view_in_ar"
                    size: 16
                    color: Theme.colors.textSecondary
                    Layout.alignment: Qt.AlignVCenter
                }
                Text {
                    Layout.fillWidth: true
                    text: Editor.projectName
                    color: Theme.colors.text
                    font.family: Theme.fontText
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.alignment: Qt.AlignVCenter
                }
                Rectangle {
                    visible: Editor.dirty
                    width: 7
                    height: 7
                    radius: 4
                    color: Theme.colors.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Badge {
                    visible: root.expanded
                    text: qsTr("sim.state." + Sim.state)
                    tone: Sim.state === "running" ? "success"
                          : Sim.state === "paused" ? "warning"
                          : Sim.state === "fault" ? "danger" : "neutral"
                    dot: true
                    height: 22
                }
                Icon {
                    name: "expand_more"
                    size: 17
                    color: Theme.colors.textMuted
                    Layout.alignment: Qt.AlignVCenter
                }
            }

            HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
            TapHandler {
                onTapped: {
                    renameField.text = Editor.projectName
                    projectPopup.open()
                }
            }

            ToolTip.visible: chipHover.hovered && !projectPopup.opened
            ToolTip.text: qsTr("project.menu")
            ToolTip.delay: 600
        }

        Item { Layout.fillWidth: !root.expanded && !root.compact }

        // Simulation cluster ----------------------------------------------
        RowLayout {
            spacing: root.compact ? 4 : 6
            Layout.alignment: Qt.AlignVCenter

            AppButton {
                id: runButton
                dense: root.compact
                iconOnly: !root.expanded
                variant: Sim.state === "running" ? "secondary" : "primary"
                iconName: Sim.state === "running" ? "pause" : (Sim.state === "fault" ? "restart_alt" : "play_arrow")
                text: Sim.state === "running" ? qsTr("sim.pause")
                      : Sim.state === "fault" ? qsTr("sim.reset") : qsTr("sim.run")
                tooltip: qsTr("tooltip.run")
                enabled: Sim.state !== "empty"
                onClicked: Sim.toggleRun()
            }
            IconButton {
                dense: root.compact
                iconName: "restart_alt"
                tooltip: qsTr("tooltip.reset")
                enabled: Sim.hasFirmware
                onClicked: Sim.reset()
            }
            AppButton {
                dense: root.compact
                iconOnly: !root.expanded
                iconName: "bolt"
                text: qsTr("sim.flash")
                variant: "secondary"
                tooltip: qsTr("tooltip.flash")
                onClicked: root.flashRequested()
            }
        }

        // Right-side utilities --------------------------------------------
        RowLayout {
            visible: root.expanded
            spacing: 2
            IconButton {
                iconName: Theme.dark ? "light_mode" : "dark_mode"
                tooltip: qsTr("tooltip.theme")
                onClicked: Theme.mode = Theme.dark ? "light" : "dark"
            }
            IconButton {
                id: langButton
                iconName: "language"
                tooltip: qsTr("tooltip.language")
                onClicked: {
                    langPopup.currentMode = App.languageMode
                    langPopup.open()
                }
            }
            IconButton {
                iconName: "help"
                tooltip: qsTr("tooltip.help")
                onClicked: root.helpRequested()
            }
            IconButton {
                iconName: "settings"
                tooltip: qsTr("tooltip.settings")
                onClicked: root.settingsRequested()
            }
        }

        IconButton {
            visible: !root.expanded
            id: moreButton
            dense: root.compact
            iconName: "more_horiz"
            tooltip: qsTr("tooltip.more")
            onClicked: morePopup.open()
        }
    }

    // Project popup --------------------------------------------------------
    Popup {
        id: projectPopup
        parent: root
        x: Math.max(8, Math.min(root.width - width - 8, projectChip.mapToItem(root, 0, 0).x))
        y: root.height + 4
        width: Math.min(336, root.width - 16)
        padding: 0
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.colors.surfaceElevated
            radius: Theme.radiusLarge
            border.width: 1
            border.color: Theme.colors.borderStrong
        }

        contentItem: ColumnLayout {
            spacing: 0

            Item { implicitHeight: 12 }
            RowLayout {
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.bottomMargin: 8
                spacing: 8
                StyledTextField {
                    id: renameField
                    Layout.fillWidth: true
                    dense: true
                    leadingIcon: "edit"
                    placeholderText: qsTr("project.renameHint")
                    onAccepted: {
                        if (text.trim().length > 0 && text.trim() !== Editor.projectName) {
                            root.renameRequested(text.trim())
                            projectPopup.close()
                        }
                    }
                }
                AppButton {
                    dense: true
                    iconOnly: true
                    iconName: "check"
                    variant: "soft"
                    tooltip: qsTr("common.apply")
                    enabled: renameField.text.trim().length > 0 && renameField.text.trim() !== Editor.projectName
                    onClicked: {
                        root.renameRequested(renameField.text.trim())
                        projectPopup.close()
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border; Layout.topMargin: 2; Layout.bottomMargin: 6 }

            Repeater {
                model: [
                    { icon: "note_add", label: qsTr("project.new"), action: "new" },
                    { icon: "folder_open", label: qsTr("project.open"), action: "open" },
                    { icon: "save", label: qsTr("project.save"), action: "save" },
                    { icon: "file_save", label: qsTr("project.saveAs"), action: "saveAs" }
                ]
                delegate: Rectangle {
                    id: actionRow
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    Layout.preferredHeight: 38
                    radius: 9
                    color: rowHover.hovered ? Theme.colors.surfaceHover : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Icon { name: actionRow.modelData.icon; size: 17; color: Theme.colors.textSecondary }
                        Text {
                            Layout.fillWidth: true
                            text: actionRow.modelData.label
                            color: Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 13
                        }
                    }
                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: {
                            projectPopup.close()
                            if (actionRow.modelData.action === "new") root.newProjectRequested()
                            else if (actionRow.modelData.action === "open") root.openProjectRequested()
                            else if (actionRow.modelData.action === "save") root.saveProjectRequested()
                            else if (actionRow.modelData.action === "saveAs") root.saveProjectAsRequested()
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border; Layout.topMargin: 6; Layout.bottomMargin: 6 }

            Text {
                Layout.leftMargin: 18
                Layout.bottomMargin: 4
                text: qsTr("project.examples")
                color: Theme.colors.textMuted
                font.family: Theme.fontText
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.letterSpacing: 0.5
            }

            Repeater {
                model: Editor.examples
                delegate: Rectangle {
                    id: exampleRow
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    Layout.bottomMargin: 2
                    Layout.preferredHeight: 48
                    radius: 10
                    color: exHover.hovered ? Theme.colors.surfaceHover : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Rectangle {
                            width: 30
                            height: 30
                            radius: 9
                            color: Theme.colors.accentSoft
                            Icon {
                                anchors.centerIn: parent
                                name: "science"
                                size: 16
                                color: Theme.colors.accent
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                text: qsTr(exampleRow.modelData.nameKey) || exampleRow.modelData.name
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: {
                                    var b = Library.board(exampleRow.modelData.board)
                                    return b.nameKey ? qsTr(b.nameKey) : exampleRow.modelData.board
                                }
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                        Icon { name: "chevron_right"; size: 16; color: Theme.colors.textMuted }
                    }
                    HoverHandler { id: exHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: {
                            projectPopup.close()
                            root.loadExampleRequested(exampleRow.modelData.id)
                        }
                    }
                }
            }
            Item { implicitHeight: 8 }
        }
    }

    // Overflow menu for compact/medium layouts ----------------------------
    Popup {
        id: morePopup
        parent: root
        x: Math.max(8, root.width - width - 10)
        y: root.height + 4
        width: 242
        padding: 0
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.colors.surfaceElevated
            radius: Theme.radiusLarge
            border.width: 1
            border.color: Theme.colors.borderStrong
        }

        contentItem: ColumnLayout {
            spacing: 0
            Item { implicitHeight: 8 }
            Repeater {
                model: [
                    { icon: Theme.dark ? "light_mode" : "dark_mode", label: qsTr("settings.theme"), action: "theme" },
                    { icon: "language", label: qsTr("settings.language"), action: "language" },
                    { icon: "help", label: qsTr("nav.help"), action: "help" },
                    { icon: "settings", label: qsTr("nav.settings"), action: "settings" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    Layout.preferredHeight: 40
                    radius: 9
                    color: mHover.hovered ? Theme.colors.surfaceHover : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Icon { name: mRow.modelData.icon; size: 18; color: Theme.colors.textSecondary }
                        Text {
                            Layout.fillWidth: true
                            text: mRow.modelData.label
                            color: Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 13
                        }
                    }
                    HoverHandler { id: mHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: {
                            morePopup.close()
                            if (mRow.modelData.action === "theme")
                                Theme.mode = Theme.dark ? "light" : "dark"
                            else if (mRow.modelData.action === "language") {
                                langPopup.currentMode = App.languageMode
                                langPopup.open()
                            } else if (mRow.modelData.action === "help")
                                root.helpRequested()
                            else if (mRow.modelData.action === "settings")
                                root.settingsRequested()
                        }
                    }
                    id: mRow
                }
            }
            Item { implicitHeight: 8 }
        }
    }

    // Language chooser -----------------------------------------------------
    LanguagePopup {
        id: langPopup
        parent: root
        x: Math.max(8, root.width - width - 12)
        y: root.height + 6
        onSelected: function(code) {
            App.setLanguage(code)
        }
        Connections {
            target: App
            function onLanguageChanged() {
                langPopup.currentMode = App.languageMode
            }
        }
    }

}
