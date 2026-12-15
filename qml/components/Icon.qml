import QtQuick
import "IconMap.js" as IconMap

// Material Symbols Rounded glyph. The bundled font is subset to the icons used
// by the application; names map to Unicode code points in IconMap.js.
Item {
    id: root
    property string name: ""
    property real size: 20
    property color color: Theme.colors.text

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size
    Accessible.ignored: true

    Text {
        anchors.centerIn: parent
        text: IconMap.icons[root.name] !== undefined ? IconMap.icons[root.name] : IconMap.icons["help"]
        color: root.color
        font.family: Theme.fontIcon
        font.pixelSize: Math.round(root.size)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        renderType: Text.QtRendering
        textFormat: Text.PlainText
    }
}
