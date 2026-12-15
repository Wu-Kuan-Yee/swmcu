import QtQuick
import QtQuick.Layouts

// Live grid of board header pin levels, used by the inspector and monitor page.
Rectangle {
    id: root

    property bool showHeader: true
    property bool scrollable: false
    property string filterText: ""

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: Theme.colors.border
    implicitHeight: pinContent.implicitHeight + 28
    implicitWidth: pinContent.implicitWidth + 28

    readonly property var pins: Sim.pinStates

    function filtered(pin) {
        if (filterText.trim().length === 0)
            return true
        return pin.label.toLowerCase().indexOf(filterText.trim().toLowerCase()) >= 0
            || pin.id.toLowerCase().indexOf(filterText.trim().toLowerCase()) >= 0
    }

    ColumnLayout {
        id: pinContent
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            visible: root.showHeader
            Layout.fillWidth: true
            spacing: 7
            Icon { name: "hub"; size: 16; color: Theme.colors.accent }
            Text {
                Layout.fillWidth: true
                text: qsTr("monitor.pins.title")
                color: Theme.colors.text
                font.family: Theme.fontText
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Badge {
                text: qsTr("library.pinCount").arg(root.pins.length)
                tone: "neutral"
                mono: true
                height: 21
            }
        }

        Text {
            visible: root.showHeader
            Layout.fillWidth: true
            text: qsTr("monitor.pins.hint")
            color: Theme.colors.textMuted
            font.family: Theme.fontText
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: 5

            Repeater {
                model: root.pins.filter(root.filtered)
                delegate: Rectangle {
                    id: pinChip
                    required property var modelData

                    readonly property bool isPower: modelData.kind === "power"
                    readonly property bool isAnalog: modelData.analog === true
                    readonly property bool high: modelData.level === 1
                    readonly property color stateColor: {
                        if (isPower) return Theme.colors.textMuted
                        if (isAnalog) return Theme.colors.info
                        return high ? Theme.colors.accent : Theme.colors.textMuted
                    }

                    implicitHeight: 26
                    implicitWidth: chipRow.implicitWidth + 16
                    radius: 8
                    color: isPower ? Theme.colors.surfaceAlt
                                   : (high || isAnalog ? Qt.rgba(stateColor.r, stateColor.g, stateColor.b, 0.12) : Theme.colors.surfaceAlt)
                    border.width: 1
                    border.color: (high || isAnalog) ? Qt.rgba(stateColor.r, stateColor.g, stateColor.b, 0.32) : Theme.colors.border

                    RowLayout {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 5
                        Rectangle {
                            width: 6
                            height: 6
                            radius: 3
                            color: pinChip.stateColor
                            opacity: pinChip.isPower ? 0.5 : 1.0
                        }
                        Text {
                            text: pinChip.modelData.label
                            color: pinChip.isPower ? Theme.colors.textMuted : Theme.colors.text
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: {
                                if (pinChip.isPower) return ""
                                if (pinChip.isAnalog) return pinChip.modelData.voltage.toFixed(2) + " V"
                                if (pinChip.high) return "1"
                                return "0"
                            }
                            color: pinChip.stateColor
                            font.family: Theme.fontMono
                            font.pixelSize: 10
                        }
                    }
                }
            }
        }

        Text {
            visible: root.pins.length === 0
            text: qsTr("sim.noFirmwareHint")
            color: Theme.colors.textMuted
            font.family: Theme.fontText
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
}
