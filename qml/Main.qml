import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: window
    visible: true
    width: 1440
    height: 900
    title: "swmcu"
    color: Theme.colors.bg

    Text {
        anchors.centerIn: parent
        text: "swmcu"
        color: Theme.colors.text
        font.family: Theme.fontDisplay
        font.pixelSize: 48
    }
}
