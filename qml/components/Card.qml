import QtQuick

Rectangle {
    id: root
    property int padding: 16
    property bool interactive: false
    property bool highlighted: false
    signal clicked()

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: highlighted ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.55)
                              : Theme.colors.border

    MouseArea {
        anchors.fill: parent
        enabled: root.interactive
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
