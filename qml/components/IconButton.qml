import QtQuick

AppButton {
    id: root
    iconOnly: true
    variant: "ghost"
    implicitWidth: implicitHeight
    Accessible.name: tooltip.length > 0 ? tooltip : iconName
}
