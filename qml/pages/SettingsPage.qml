import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    signal navigateRequested(string page)

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180

    readonly property var themeModes: [
        { value: "auto", label: qsTr("settings.theme.auto"), desc: qsTr("settings.theme.autoDesc"), icon: "brightness_auto" },
        { value: "dark", label: qsTr("settings.theme.dark"), desc: qsTr("settings.theme.darkDesc"), icon: "dark_mode" },
        { value: "light", label: qsTr("settings.theme.light"), desc: qsTr("settings.theme.lightDesc"), icon: "light_mode" }
    ]

    readonly property var accents: [
        { name: "cyan", label: qsTr("settings.accent.cyan") },
        { name: "amber", label: qsTr("settings.accent.amber") },
        { name: "violet", label: qsTr("settings.accent.violet") },
        { name: "emerald", label: qsTr("settings.accent.emerald") },
        { name: "rose", label: qsTr("settings.accent.rose") }
    ]

    readonly property var qualities: [
        { value: "low", label: qsTr("settings.quality.low") },
        { value: "medium", label: qsTr("settings.quality.medium") },
        { value: "high", label: qsTr("settings.quality.high") }
    ]

    function resetPreferences() {
        Theme.mode = "auto"
        Theme.accentName = "cyan"
        App.setLanguage("system")
        App.quality = App.mobile ? "medium" : "high"
        App.showGrid = true
        App.snapToGrid = true
        App.turbo = false
        App.autoRun = true
        App.serialTimestamps = true
        App.reduceMotion = false
        App.notify(qsTr("settings.resetDone"), "success")
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.colors.canvas
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded

        ColumnLayout {
            width: Math.min(scroll.availableWidth, 1040)
            x: Math.max(0, (scroll.availableWidth - width) / 2)
            spacing: page.compact ? 12 : 16

            // Header ---------------------------------------------------------
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                Layout.topMargin: page.compact ? 16 : 24
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    RowLayout {
                        spacing: 9
                        Rectangle {
                            width: 36
                            height: 36
                            radius: 11
                            color: Theme.colors.accentSoft
                            Icon { anchors.centerIn: parent; name: "settings"; size: 20; color: Theme.colors.accent }
                        }
                        Text {
                            text: qsTr("settings.title")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: page.compact ? 24 : 30
                            font.weight: Font.Bold
                            font.letterSpacing: -0.4
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("settings.subtitle")
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: page.compact ? 13 : 14
                        wrapMode: Text.Wrap
                    }
                }
                AppButton {
                    visible: !page.compact
                    dense: true
                    iconName: "restart_alt"
                    text: qsTr("settings.resetAction")
                    variant: "secondary"
                    tooltip: qsTr("settings.resetDesc")
                    onClicked: page.resetPreferences()
                }
            }

            // Appearance -----------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: appearanceCol.implicitHeight + 34
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: appearanceCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "palette"; size: 18; color: Theme.colors.accent }
                        Text {
                            text: qsTr("settings.appearance")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }
                    }

                    // Theme mode
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: qsTr("settings.theme")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: page.compact ? 1 : 3
                            columnSpacing: 10
                            rowSpacing: 10
                            Repeater {
                                model: page.themeModes
                                delegate: Rectangle {
                                    id: modeCard
                                    required property var modelData
                                    readonly property bool active: Theme.mode === modelData.value
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: page.compact ? 58 : 78
                                    radius: 13
                                    color: active ? Theme.colors.accentSoft : (modeHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt)
                                    border.width: active ? 2 : 1
                                    border.color: active ? Theme.colors.accent : Theme.colors.border

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 13
                                        anchors.rightMargin: 12
                                        spacing: 10
                                        Rectangle {
                                            width: 34
                                            height: 34
                                            radius: 10
                                            color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.2)
                                                          : Theme.colors.surface
                                            Icon {
                                                anchors.centerIn: parent
                                                name: modeCard.modelData.icon
                                                size: 18
                                                color: active ? Theme.colors.accent : Theme.colors.textSecondary
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1
                                            Text {
                                                text: modeCard.modelData.label
                                                color: modeCard.active ? Theme.colors.accent : Theme.colors.text
                                                font.family: Theme.fontText
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: modeCard.modelData.desc
                                                color: Theme.colors.textMuted
                                                font.family: Theme.fontText
                                                font.pixelSize: 11
                                                wrapMode: Text.Wrap
                                                elide: Text.ElideRight
                                                maximumLineCount: page.compact ? 1 : 2
                                            }
                                        }
                                        Icon {
                                            visible: modeCard.active
                                            name: "check_circle"
                                            size: 18
                                            color: Theme.colors.accent
                                        }
                                    }
                                    HoverHandler { id: modeHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: Theme.mode = modeCard.modelData.value }
                                }
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    // Accent
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: qsTr("settings.accent")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            Repeater {
                                model: page.accents
                                delegate: Rectangle {
                                    id: accentChip
                                    required property var modelData
                                    readonly property bool active: Theme.accentName === modelData.name
                                    readonly property color swatch: Theme.accentColor(modelData.name)
                                    implicitWidth: accentRow.implicitWidth + 20
                                    implicitHeight: 38
                                    radius: 11
                                    color: active ? Theme.colors.surfaceAlt : (accentHover.hovered ? Theme.colors.surfaceHover : "transparent")
                                    border.width: 1
                                    border.color: active ? Theme.colors.accent : Theme.colors.border

                                    RowLayout {
                                        id: accentRow
                                        anchors.centerIn: parent
                                        spacing: 6
                                        Rectangle {
                                            width: 18
                                            height: 18
                                            radius: 9
                                            color: accentChip.swatch
                                            border.width: 2
                                            border.color: Theme.colors.surface
                                            Icon {
                                                visible: accentChip.active
                                                anchors.centerIn: parent
                                                name: "check"
                                                size: 12
                                                color: "#06141a"
                                            }
                                        }
                                        Text {
                                            text: accentChip.modelData.label
                                            color: accentChip.active ? Theme.colors.text : Theme.colors.textSecondary
                                            font.family: Theme.fontText
                                            font.pixelSize: 12
                                            font.weight: accentChip.active ? Font.DemiBold : Font.Medium
                                        }
                                    }
                                    HoverHandler { id: accentHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: Theme.accentName = accentChip.modelData.name }
                                }
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    // Language
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Rectangle {
                            width: 36
                            height: 36
                            radius: 11
                            color: Theme.colors.surfaceAlt
                            Icon { anchors.centerIn: parent; name: "language"; size: 18; color: Theme.colors.textSecondary }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                text: qsTr("settings.language")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                text: App.languageMode === "system" ? qsTr("settings.language.auto") + " · " + App.languageNativeName : App.languageNativeName
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                        AppButton {
                            dense: true
                            iconName: "translate"
                            text: page.compact ? "" : qsTr("settings.language")
                            iconOnly: page.compact
                            variant: "secondary"
                            onClicked: {
                                langPopup.currentMode = App.languageMode
                                langPopup.open()
                            }
                        }
                    }
                }
            }

            // Workbench ------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: workbenchCol.implicitHeight + 34
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: workbenchCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "view_in_ar"; size: 18; color: Theme.colors.accent }
                        Text {
                            text: qsTr("settings.workbench")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }
                    }

                    // Show grid
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.showGrid"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.showGridDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.showGrid
                            onToggled: App.showGrid = checked
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    // Snap
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.snap"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.snapDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.snapToGrid
                            onToggled: App.snapToGrid = checked
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    // Quality
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.quality"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.qualityDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        Segmented {
                            dense: true
                            options: page.qualities
                            value: App.quality
                            onSelected: function(v) { App.quality = v }
                        }
                    }
                }
            }

            // Simulation -----------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: simCol.implicitHeight + 34
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: simCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "speed"; size: 18; color: Theme.colors.accent }
                        Text {
                            text: qsTr("settings.simulation")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.turbo"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.turboDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.turbo
                            onToggled: App.turbo = checked
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.autoRun"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.autoRunDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.autoRun
                            onToggled: App.autoRun = checked
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.timestamps"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.timestampsDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.serialTimestamps
                            onToggled: App.serialTimestamps = checked
                        }
                    }
                }
            }

            // Accessibility --------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: accessCol.implicitHeight + 34
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: accessCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "animation"; size: 18; color: Theme.colors.accent }
                        Text {
                            text: qsTr("settings.accessibility")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: qsTr("settings.reduceMotion"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 13; font.weight: Font.DemiBold }
                            Text { Layout.fillWidth: true; text: qsTr("settings.reduceMotionDesc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11; wrapMode: Text.Wrap }
                        }
                        ToggleSwitch {
                            checked: App.reduceMotion
                            onToggled: App.reduceMotion = checked
                        }
                    }
                }
            }

            // About ----------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: aboutCol.implicitHeight + 34
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: aboutCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Image {
                            source: "qrc:/resources/icons/swmcu-mark.png"
                            sourceSize.width: 96
                            sourceSize.height: 96
                            width: 52
                            height: 52
                            smooth: true
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                text: "swmcu"
                                color: Theme.colors.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: 21
                                font.weight: Font.Bold
                            }
                            Text {
                                text: qsTr("app.tagline") + " · " + qsTr("settings.about.version") + " " + App.appVersion
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 12
                            }
                        }
                        Badge {
                            text: "MIT"
                            tone: "neutral"
                            mono: true
                            height: 22
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("settings.about.body")
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        lineHeight: 1.4
                        wrapMode: Text.Wrap
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 7
                        Text { text: qsTr("settings.about.version"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { text: App.appVersion; color: Theme.colors.text; font.family: Theme.fontMono; font.pixelSize: 12 }
                        Text { text: qsTr("settings.about.qt"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { text: App.qtVersion; color: Theme.colors.text; font.family: Theme.fontMono; font.pixelSize: 12 }
                        Text { text: qsTr("settings.about.platform"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { Layout.fillWidth: true; text: App.platformName; color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 12; elide: Text.ElideRight }
                        Text { text: qsTr("settings.about.license"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { text: qsTr("settings.about.licenseValue"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { text: qsTr("settings.about.fonts"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 12 }
                        Text { Layout.fillWidth: true; text: qsTr("settings.about.fontsValue"); color: Theme.colors.text; font.family: Theme.fontText; font.pixelSize: 12; wrapMode: Text.Wrap }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        AppButton {
                            dense: true
                            iconName: "keyboard"
                            text: qsTr("settings.about.shortcutsAction")
                            variant: "secondary"
                            onClicked: page.navigateRequested("help")
                        }
                        Item { Layout.fillWidth: true }
                        AppButton {
                            dense: true
                            iconName: "restart_alt"
                            text: qsTr("settings.resetAction")
                            variant: "ghost"
                            tooltip: qsTr("settings.resetDesc")
                            onClicked: page.resetPreferences()
                        }
                    }
                }
            }

            Item { implicitHeight: page.compact ? 16 : 28 }
        }
    }

    LanguagePopup {
        id: langPopup
        parent: page
        x: Math.max(12, (page.width - width) / 2)
        y: Math.max(70, (page.height - height) / 2)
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
