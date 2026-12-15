import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    property string text: ""
    property string iconName: ""
    property string tone: "neutral" // neutral, accent, success, warning, danger, info
    property bool dot: false
    property bool mono: false
    property bool interactive: false
    signal clicked()

    readonly property color toneColor: {
        switch (tone) {
        case "accent": return Theme.colors.accent
        case "success": return Theme.colors.success
        case "warning": return Theme.colors.warning
        case "danger": return Theme.colors.danger
        case "info": return Theme.colors.info
        default: return Theme.colors.textSecondary
        }
    }

    implicitHeight: 24
    implicitWidth: content.implicitWidth + 18
    radius: 8
    color: {
        if (tone === "accent") return Theme.colors.accentSoft
        if (tone === "success") return Theme.colors.successSoft
        if (tone === "warning") return Theme.colors.warningSoft
        if (tone === "danger") return Theme.colors.dangerSoft
        if (tone === "info") return Theme.colors.infoSoft
        return Theme.colors.surfaceAlt
    }
    border.width: 1
    border.color: Qt.rgba(toneColor.r, toneColor.g, toneColor.b, 0.22)
    opacity: enabled ? 1.0 : 0.5

    RowLayout {
        id: content
        anchors.centerIn: parent
        spacing: 5
        Rectangle {
            visible: root.dot
            width: 6
            height: 6
            radius: 3
            color: root.toneColor
            Layout.alignment: Qt.AlignVCenter
        }
        Icon {
            visible: root.iconName.length > 0
            name: root.iconName
            size: 14
            color: root.toneColor
            Layout.alignment: Qt.AlignVCenter
        }
        Text {
            text: root.text
            color: root.toneColor
            font.family: root.mono ? Theme.fontMono : Theme.fontText
            font.pixelSize: 12
            font.weight: Font.DemiBold
            font.letterSpacing: 0.2
            Layout.alignment: Qt.AlignVCenter
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.interactive
        cursorShape: root.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
