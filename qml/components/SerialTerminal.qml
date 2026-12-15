import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Serial console: live UART output with optional timestamps and a send line.
Rectangle {
    id: root

    property bool compact: false
    property bool showHeader: true
    property alias inputField: input

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: Theme.colors.border

    function sendCurrent() {
        if (input.text.length === 0)
            return
        Sim.sendSerial(input.text)
        input.text = ""
        input.forceActiveFocus()
    }

    function scrollToEnd() {
        Qt.callLater(function() {
            if (!scroll.contentItem)
                return
            var maxY = Math.max(0, scroll.contentItem.contentHeight - scroll.height)
            scroll.contentItem.contentY = maxY
        })
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.compact ? 10 : 14
        spacing: root.compact ? 8 : 10

        RowLayout {
            visible: root.showHeader
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                width: 28
                height: 28
                radius: 9
                color: Theme.colors.accentSoft
                Icon {
                    anchors.centerIn: parent
                    name: "terminal"
                    size: 16
                    color: Theme.colors.accent
                }
            }
            Text {
                text: qsTr("monitor.serial.title")
                color: Theme.colors.text
                font.family: Theme.fontText
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Badge {
                visible: Sim.state === "running"
                text: qsTr("sim.state.running")
                tone: "success"
                dot: true
                height: 22
            }
            Item { Layout.fillWidth: true }

            AppButton {
                dense: true
                iconOnly: true
                iconName: "timer"
                variant: "ghost"
                active: Sim.serialTimestamps
                tooltip: qsTr("monitor.serial.timestamps")
                onClicked: Sim.serialTimestamps = !Sim.serialTimestamps
            }
            AppButton {
                dense: true
                iconOnly: true
                iconName: "content_copy"
                variant: "ghost"
                tooltip: qsTr("common.copy")
                enabled: Sim.serialText.length > 0
                onClicked: {
                    App.copyText(Sim.serialText)
                    App.notify(qsTr("toast.copied"), "info")
                }
            }
            AppButton {
                dense: true
                iconOnly: true
                iconName: "delete"
                variant: "ghost"
                tooltip: qsTr("monitor.serial.clear")
                enabled: Sim.serialText.length > 0
                onClicked: Sim.clearSerial()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            radius: 12
            color: Theme.colors.bg
            border.width: 1
            border.color: Theme.colors.border
            clip: true

            ScrollView {
                id: scroll
                anchors.fill: parent
                anchors.margins: 2
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical.policy: ScrollBar.AsNeeded

                TextArea {
                    id: output
                    width: scroll.availableWidth
                    text: Sim.serialText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextArea.WrapAnywhere
                    color: Theme.colors.text
                    selectionColor: Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.35)
                    selectedTextColor: Theme.colors.text
                    font.family: Theme.fontMono
                    font.pixelSize: root.compact ? 12 : 13
                    leftPadding: 12
                    rightPadding: 12
                    topPadding: 10
                    bottomPadding: 10
                    background: Rectangle { color: "transparent" }
                    onTextChanged: root.scrollToEnd()
                }
            }

            Column {
                anchors.centerIn: parent
                spacing: 8
                visible: Sim.serialText.length === 0
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "terminal"
                    size: 28
                    color: Theme.colors.textMuted
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("monitor.serial.empty")
                    color: Theme.colors.textSecondary
                    font.family: Theme.fontText
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(360, scroll.width - 40)
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("monitor.serial.emptyHint")
                    color: Theme.colors.textMuted
                    font.family: Theme.fontText
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    lineHeight: 1.3
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            StyledTextField {
                id: input
                Layout.fillWidth: true
                dense: root.compact
                leadingIcon: "keyboard"
                mono: true
                placeholderText: qsTr("monitor.serial.placeholder")
                enabled: Sim.hasFirmware
                onAccepted: root.sendCurrent()
            }
            AppButton {
                dense: root.compact
                iconName: "arrow_forward"
                text: root.compact ? "" : qsTr("monitor.serial.send")
                iconOnly: root.compact
                tooltip: qsTr("monitor.serial.send")
                variant: "primary"
                enabled: input.text.length > 0 && Sim.hasFirmware
                onClicked: root.sendCurrent()
            }
        }
    }
}
