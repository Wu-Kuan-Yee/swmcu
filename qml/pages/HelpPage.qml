import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    signal navigateRequested(string page)

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180

    readonly property var steps: [
        { n: "01", icon: "developer_board", title: qsTr("help.start.step1.title"), body: qsTr("help.start.step1.body") },
        { n: "02", icon: "cable", title: qsTr("help.start.step2.title"), body: qsTr("help.start.step2.body") },
        { n: "03", icon: "bolt", title: qsTr("help.start.step3.title"), body: qsTr("help.start.step3.body") },
        { n: "04", icon: "touch_app", title: qsTr("help.start.step4.title"), body: qsTr("help.start.step4.body") }
    ]

    readonly property var mouseRows: [
        { icon: "360", text: qsTr("help.mouse.orbit") },
        { icon: "pan_tool", text: qsTr("help.mouse.pan") },
        { icon: "zoom_in", text: qsTr("help.mouse.zoom") },
        { icon: "near_me", text: qsTr("help.mouse.select") },
        { icon: "touch_app", text: qsTr("help.mouse.press") }
    ]

    readonly property var touchRows: [
        { icon: "360", text: qsTr("help.touch.orbit") },
        { icon: "pan_tool", text: qsTr("help.touch.pan") },
        { icon: "pinch", text: qsTr("help.touch.zoom") },
        { icon: "draw", text: qsTr("help.touch.tap") }
    ]

    readonly property var keyRows: [
        { keys: ["↑", "↓", "←", "→"], text: qsTr("help.keys.camera") },
        { keys: ["1", "2", "3", "4"], text: qsTr("help.keys.views") },
        { keys: ["V", "W", "S", "E"], text: qsTr("help.keys.tools") },
        { keys: ["R", "Del", "Esc"], text: qsTr("help.keys.edit") },
        { keys: ["F5", "Ctrl+R"], text: qsTr("help.keys.run") },
        { keys: ["Ctrl+N", "Ctrl+O", "Ctrl+S"], text: qsTr("help.keys.project") },
        { keys: ["Ctrl+1–4", "F1"], text: qsTr("help.keys.pages") }
    ]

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
                            Icon { anchors.centerIn: parent; name: "help"; size: 20; color: Theme.colors.accent }
                        }
                        Text {
                            text: qsTr("help.title")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: page.compact ? 24 : 30
                            font.weight: Font.Bold
                            font.letterSpacing: -0.4
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("help.subtitle")
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: page.compact ? 13 : 14
                        wrapMode: Text.Wrap
                    }
                }
                AppButton {
                    dense: true
                    iconName: "arrow_back"
                    text: page.compact ? "" : qsTr("common.back")
                    iconOnly: page.compact
                    variant: "secondary"
                    tooltip: qsTr("tooltip.back")
                    onClicked: page.navigateRequested("workbench")
                }
            }

            // Get started ----------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                spacing: 10

                RowLayout {
                    spacing: 8
                    Icon { name: "rocket_launch"; size: 18; color: Theme.colors.accent }
                    Text {
                        text: qsTr("help.start.title")
                        color: Theme.colors.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: page.compact ? 1 : 2
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: page.steps
                        delegate: Rectangle {
                            id: stepRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: stepCol.implicitHeight + 30
                            radius: Theme.radiusLarge
                            color: Theme.colors.surface
                            border.width: 1
                            border.color: Theme.colors.border

                            ColumnLayout {
                                id: stepCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 9
                                    Rectangle {
                                        width: 38
                                        height: 38
                                        radius: 11
                                        color: Theme.colors.accentSoft
                                        Text {
                                            anchors.centerIn: parent
                                            text: stepRow.modelData.n
                                            color: Theme.colors.accent
                                            font.family: Theme.fontMono
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: stepRow.modelData.title
                                        color: Theme.colors.text
                                        font.family: Theme.fontText
                                        font.pixelSize: 14
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.Wrap
                                    }
                                    Icon { name: stepRow.modelData.icon; size: 18; color: Theme.colors.textMuted }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: stepRow.modelData.body
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    lineHeight: 1.4
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
            }

            // Input reference ------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                columns: page.compact ? 1 : 2
                columnSpacing: 12
                rowSpacing: 12

                // Mouse & trackpad
                Rectangle {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: mouseCol.implicitHeight + 32
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border

                    ColumnLayout {
                        id: mouseCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 9
                        RowLayout {
                            spacing: 8
                            Icon { name: "mouse"; size: 18; color: Theme.colors.accent }
                            Text {
                                text: qsTr("help.mouse.title")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                        }
                        Repeater {
                            model: page.mouseRows
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 8
                                Icon { name: helpRow.modelData.icon; size: 15; color: Theme.colors.textMuted }
                                Text {
                                    Layout.fillWidth: true
                                    text: helpRow.modelData.text
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                                id: helpRow
                            }
                        }
                    }
                }

                // Touch & stylus
                Rectangle {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: touchCol.implicitHeight + 32
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border

                    ColumnLayout {
                        id: touchCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 9
                        RowLayout {
                            spacing: 8
                            Icon { name: "touch_app"; size: 18; color: Theme.colors.accent }
                            Text {
                                text: qsTr("help.touch.title")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                        }
                        Repeater {
                            model: page.touchRows
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 8
                                Icon { name: touchRow.modelData.icon; size: 15; color: Theme.colors.textMuted }
                                Text {
                                    Layout.fillWidth: true
                                    text: touchRow.modelData.text
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                                id: touchRow
                            }
                        }
                    }
                }
            }

            // Keyboard -------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: keyCol.implicitHeight + 32
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                ColumnLayout {
                    id: keyCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 10

                    RowLayout {
                        spacing: 8
                        Icon { name: "keyboard"; size: 18; color: Theme.colors.accent }
                        Text {
                            text: qsTr("help.keys.title")
                            color: Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                    }

                    Repeater {
                        model: page.keyRows
                        delegate: RowLayout {
                            id: keyLine
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10

                            Flow {
                                Layout.preferredWidth: page.compact ? 110 : 170
                                spacing: 4
                                Repeater {
                                    model: keyLine.modelData.keys
                                    delegate: Rectangle {
                                        required property var modelData
                                        implicitWidth: keyText.implicitWidth + 14
                                        implicitHeight: 24
                                        radius: 6
                                        color: Theme.colors.surfaceAlt
                                        border.width: 1
                                        border.color: Theme.colors.border
                                        Text {
                                            id: keyText
                                            anchors.centerIn: parent
                                            text: modelData
                                            color: Theme.colors.text
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: keyLine.modelData.text
                                color: Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }

            // About ----------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 8
                Layout.rightMargin: page.compact ? 14 : 8
                implicitHeight: aboutRow.implicitHeight + 32
                radius: Theme.radiusLarge
                color: Theme.colors.surface
                border.width: 1
                border.color: Theme.colors.border

                RowLayout {
                    id: aboutRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 14

                    Image {
                        source: "qrc:/resources/icons/swmcu-mark.png"
                        sourceSize.width: 96
                        sourceSize.height: 96
                        width: 58
                        height: 58
                        smooth: true
                        Layout.alignment: Qt.AlignTop
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: qsTr("help.about.title")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("help.about.body")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                            lineHeight: 1.4
                            wrapMode: Text.Wrap
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("help.about.license")
                            color: Theme.colors.textMuted
                            font.family: Theme.fontText
                            font.pixelSize: 11
                            lineHeight: 1.35
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            Item { implicitHeight: page.compact ? 16 : 28 }
        }
    }
}
