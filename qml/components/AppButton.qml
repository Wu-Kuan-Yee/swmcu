import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Button {
    id: root

    property string variant: "secondary" // primary, secondary, soft, ghost, danger, surface
    property string iconName: ""
    property bool iconOnly: false
    property bool dense: false
    property bool active: false
    property string tooltip: ""
    property color foreground: "transparent" // optional override

    readonly property color fg: {
        if (!root.enabled)
            return Theme.colors.textMuted
        if (root.variant === "primary")
            return Theme.colors.onAccent
        if (root.variant === "danger")
            return Theme.colors.danger
        if (root.variant === "soft" || root.active)
            return Theme.colors.accent
        if (root.variant === "ghost")
            return root.hovered ? Theme.colors.text : Theme.colors.textSecondary
        return Theme.colors.text
    }

    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    leftPadding: iconOnly ? 0 : (dense ? 11 : 14)
    rightPadding: iconOnly ? 0 : (dense ? 11 : 14)
    topPadding: 0
    bottomPadding: 0
    implicitHeight: dense ? 34 : 38
    implicitWidth: iconOnly ? implicitHeight : Math.max(implicitHeight, contentRow.implicitWidth + leftPadding + rightPadding)
    opacity: enabled ? 1.0 : 0.55

    contentItem: Item {
        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: 7
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.iconName.length > 0
                name: root.iconName
                size: root.dense ? 17 : 18
                color: root.foreground.a > 0 ? root.foreground : root.fg
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !root.iconOnly && root.text.length > 0
                text: root.text
                color: root.foreground.a > 0 ? root.foreground : root.fg
                font.family: Theme.fontText
                font.pixelSize: root.dense ? 13 : 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
        }
    }

    background: Rectangle {
        id: bg
        radius: root.dense ? 9 : 10
        color: {
            if (!root.enabled)
                return root.variant === "primary" ? Theme.colors.surfaceAlt : Theme.colors.surfaceAlt
            if (root.variant === "primary")
                return root.down ? Qt.darker(Theme.colors.accent, 1.14)
                                 : root.hovered ? Theme.colors.accentHover : Theme.colors.accent
            if (root.variant === "soft")
                return root.hovered || root.active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.24)
                                                   : Theme.colors.accentSoft
            if (root.variant === "danger")
                return root.hovered || root.down ? Qt.rgba(Theme.colors.danger.r, Theme.colors.danger.g, Theme.colors.danger.b, 0.20)
                                                 : Theme.colors.dangerSoft
            if (root.variant === "ghost")
                return (root.hovered || root.active) ? Theme.colors.surfaceHover : "transparent"
            if (root.variant === "surface")
                return root.hovered ? Theme.colors.surfaceHover : Theme.colors.surface
            return root.hovered || root.active ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt
        }
        border.width: (root.variant === "secondary" || root.variant === "surface") ? 1 : 0
        border.color: root.active ? Theme.colors.accent : Theme.colors.border

        Rectangle {
            visible: root.activeFocus
            anchors.fill: parent
            anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"
            border.width: 2
            border.color: Theme.colors.accent
            z: 10
        }
    }

    ToolTip.visible: root.hovered && root.tooltip.length > 0
    ToolTip.text: root.tooltip
    ToolTip.delay: 500
    ToolTip.timeout: 4000
}
