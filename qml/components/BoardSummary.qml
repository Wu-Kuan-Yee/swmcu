import QtQuick
import QtQuick.Layouts

// Board identity + live firmware summary, shared by the inspector empty state,
// board selection and the firmware/blog side panels.
Rectangle {
    id: root

    property bool showFirmware: true
    signal firmwareRequested()

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: Theme.colors.border
    implicitHeight: summaryCol.implicitHeight + 28
    implicitWidth: summaryCol.implicitWidth + 28

    readonly property var board: Library.board(Editor.boardId)

    ColumnLayout {
        id: summaryCol
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Rectangle {
                width: 68
                height: 52
                radius: 12
                color: Theme.colors.surfaceAlt
                border.width: 1
                border.color: Theme.colors.border
                PartGlyph {
                    anchors.centerIn: parent
                    width: 58
                    height: 44
                    glyph: "board"
                    accent: root.board.accent ? root.board.accent : Theme.colors.accent
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    text: root.board.nameKey ? qsTr(root.board.nameKey) : Editor.boardId
                    color: Theme.colors.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Text {
                    Layout.fillWidth: true
                    text: root.board.mcu || ""
                    color: Theme.colors.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
            Badge {
                text: (root.board.arch || "").toUpperCase()
                tone: root.board.arch === "arm" ? "accent" : (root.board.arch === "riscv" ? "warning" : "info")
                mono: true
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.board.descKey ? qsTr(root.board.descKey) : ""
            color: Theme.colors.textSecondary
            font.family: Theme.fontText
            font.pixelSize: 12
            lineHeight: 1.35
            wrapMode: Text.Wrap
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8
            rowSpacing: 8

            Repeater {
                model: [
                    { label: qsTr("inspector.clock"), value: (root.board.clockHz ? (root.board.clockHz / 1e6) : 0) + " MHz", icon: "speed" },
                    { label: qsTr("inspector.flashUsage"), value: Math.round((root.board.flashSize || 0) / 1024) + " KB", icon: "memory" },
                    { label: qsTr("board.sram"), value: Math.round((root.board.sramSize || 0) / 1024) + " KB", icon: "developer_board" },
                    { label: qsTr("board.pins"), value: String(root.board.pins ? root.board.pins.length : 0), icon: "hub" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: 10
                    color: Theme.colors.surfaceAlt
                    border.width: 1
                    border.color: Theme.colors.border

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 7
                        Icon { name: rowData.modelData.icon; size: 15; color: Theme.colors.textMuted }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                text: rowData.modelData.label
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                            Text {
                                text: rowData.modelData.value
                                color: Theme.colors.text
                                font.family: Theme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    id: rowData
                }
            }
        }

        Rectangle {
            visible: root.showFirmware
            Layout.fillWidth: true
            implicitHeight: firmwareCol.implicitHeight + 20
            radius: 12
            color: Theme.colors.bg
            border.width: 1
            border.color: Theme.colors.border

            ColumnLayout {
                id: firmwareCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 11
                anchors.rightMargin: 11
                spacing: 7

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 7
                    Icon {
                        name: "memory"
                        size: 16
                        color: Sim.state === "running" ? Theme.colors.success : Theme.colors.textMuted
                    }
                    Text {
                        Layout.fillWidth: true
                        text: Sim.hasFirmware ? Sim.firmwareName : qsTr("sim.noFirmware")
                        color: Theme.colors.text
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                    Badge {
                        text: qsTr("sim.state." + Sim.state)
                        tone: Sim.state === "running" ? "success" : Sim.state === "paused" ? "warning" : Sim.state === "fault" ? "danger" : "neutral"
                        dot: true
                        height: 21
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 5
                    radius: 3
                    color: Theme.colors.surfaceAlt
                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, Sim.flashSize > 0 ? Sim.flashUsed / Sim.flashSize : 0))
                        height: parent.height
                        radius: 3
                        color: Theme.colors.accent
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("inspector.flashUsage") + " · " + Sim.flashUsed + " / " + Sim.flashSize + " B"
                        color: Theme.colors.textMuted
                        font.family: Theme.fontText
                        font.pixelSize: 11
                    }
                    AppButton {
                        dense: true
                        iconOnly: true
                        iconName: "arrow_forward"
                        variant: "soft"
                        tooltip: qsTr("workbench.openMonitor")
                        onClicked: root.firmwareRequested()
                    }
                }
            }
        }
    }
}
