import QtQuick
import QtQuick.Controls

TextField {
    id: root

    property string leadingIcon: ""
    property bool mono: false
    property bool dense: false

    implicitHeight: dense ? 36 : 40
    leftPadding: leadingIcon.length > 0 ? 36 : 12
    rightPadding: 12
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.colors.text
    placeholderTextColor: Theme.colors.textMuted
    selectionColor: Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.35)
    selectedTextColor: Theme.colors.text
    font.family: mono ? Theme.fontMono : Theme.fontText
    font.pixelSize: dense ? 13 : 14
    selectByMouse: true
    hoverEnabled: true

    background: Rectangle {
        radius: 10
        color: root.hovered || root.activeFocus ? Theme.colors.surfaceElevated : Theme.colors.surfaceAlt
        border.width: 1
        border.color: root.activeFocus ? Theme.colors.accent : Theme.colors.border

        Icon {
            visible: root.leadingIcon.length > 0
            anchors.left: parent.left
            anchors.leftMargin: 11
            anchors.verticalCenter: parent.verticalCenter
            name: root.leadingIcon
            size: 17
            color: root.activeFocus ? Theme.colors.accent : Theme.colors.textMuted
        }
    }
}
