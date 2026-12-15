import QtQuick
import QtQuick.Controls

Switch {
    id: root

    implicitWidth: 54
    implicitHeight: 32
    padding: 0

    indicator: Rectangle {
        width: 46
        height: 26
        implicitWidth: 46
        implicitHeight: 26
        x: 0
        y: (root.height - height) / 2
        radius: 13
        color: root.checked ? Theme.colors.accent : Theme.colors.surfaceAlt
        border.width: 1
        border.color: root.checked ? Theme.colors.accent : Theme.colors.borderStrong

        Rectangle {
            width: 18
            height: 18
            radius: 9
            y: 3
            x: root.checked ? parent.width - width - 4 : 4
            color: root.checked ? Theme.colors.onAccent : Theme.colors.textSecondary
            Behavior on x {
                enabled: !App.reduceMotion
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }
            Behavior on color {
                ColorAnimation { duration: 140 }
            }
        }

        Rectangle {
            visible: root.activeFocus
            anchors.fill: parent
            anchors.margins: -3
            radius: 16
            color: "transparent"
            border.width: 2
            border.color: Theme.colors.accent
        }
    }

    contentItem: Item {}
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
}
