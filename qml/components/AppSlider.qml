import QtQuick
import QtQuick.Controls

Slider {
    id: root

    implicitHeight: 28
    implicitWidth: 180
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + (root.availableHeight - height) / 2
        width: root.availableWidth
        height: 6
        radius: 3
        color: Theme.colors.surfaceAlt
        border.width: 1
        border.color: Theme.colors.border

        Rectangle {
            width: Math.max(0, root.visualPosition * parent.width)
            height: parent.height
            radius: 3
            color: Theme.colors.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + (root.availableHeight - height) / 2
        width: 20
        height: 20
        radius: 10
        color: root.pressed ? Theme.colors.accent : Theme.colors.surfaceElevated
        border.width: 2
        border.color: Theme.colors.accent

        Rectangle {
            visible: root.activeFocus
            anchors.fill: parent
            anchors.margins: -5
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.45)
        }
    }
}
