import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A compact single-choice segmented control.
// options: [{ value: "...", label: "...", icon: "..." }]
Rectangle {
    id: root

    property var options: []
    property var value: ""
    property bool fullWidth: false
    property bool dense: false
    signal selected(var newValue)

    color: Theme.colors.surfaceAlt
    radius: dense ? 10 : 12
    border.width: 1
    border.color: Theme.colors.border
    implicitHeight: dense ? 34 : 40
    implicitWidth: row.implicitWidth + 8

    function indexOfValue(v) {
        for (var i = 0; i < options.length; ++i) {
            if (options[i].value === v)
                return i
        }
        return -1
    }

    Row {
        id: row
        anchors.fill: parent
        anchors.margins: 4
        spacing: 3

        Repeater {
            model: root.options
            delegate: Rectangle {
                id: pill
                required property var modelData
                required property int index
                readonly property bool active: modelData.value === root.value
                width: root.fullWidth ? (row.width - row.spacing * (root.options.length - 1)) / Math.max(1, root.options.length)
                                      : Math.max(implicitW, 60)
                height: row.height
                radius: root.dense ? 8 : 9
                color: active ? Theme.colors.surfaceElevated : (hover.hovered ? Theme.colors.surfaceHover : "transparent")
                border.width: active ? 1 : 0
                border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.45) : "transparent"

                readonly property real implicitW: (modelData.icon ? 26 : 0) + label.implicitWidth + 22

                Row {
                    id: pillContent
                    anchors.centerIn: parent
                    spacing: 5
                    Icon {
                        visible: pill.modelData.icon !== undefined && pill.modelData.icon.length > 0
                        name: pill.modelData.icon || ""
                        size: root.dense ? 15 : 16
                        color: pill.active ? Theme.colors.accent : Theme.colors.textSecondary
                    }
                    Text {
                        id: label
                        text: pill.modelData.label
                        color: pill.active ? Theme.colors.text : Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: root.dense ? 12 : 13
                        font.weight: pill.active ? Font.DemiBold : Font.Medium
                    }
                }

                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: root.selected(pill.modelData.value)
                }
            }
        }
    }
}
