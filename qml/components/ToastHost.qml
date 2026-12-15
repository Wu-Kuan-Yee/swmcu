import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Stacked, self-dismissing notifications anchored to the bottom of the window.
Item {
    id: root

    property bool compact: false
    property int bottomInset: compact ? 76 : 22
    visible: list.count > 0
    z: 1000

    function show(message, level) {
        if (!message || message.length === 0)
            return
        toasts.append({ message: String(message), level: String(level || "info") })
        if (toasts.count > 4)
            toasts.remove(0)
    }

    function removeAt(index) {
        if (index >= 0 && index < toasts.count)
            toasts.remove(index)
    }

    ListModel { id: toasts }

    ListView {
        id: list
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.bottomInset
        width: Math.min(540, root.width - 24)
        height: Math.min(contentHeight, root.height - 32)
        spacing: 8
        interactive: false
        clip: false
        model: toasts
        verticalLayoutDirection: ListView.BottomToTop

        delegate: Rectangle {
            id: toast
            required property string message
            required property string level
            required property int index

            width: list.width
            height: toastRow.implicitHeight + 20
            radius: 13
            color: Theme.colors.surfaceElevated
            border.width: 1
            border.color: {
                if (level === "error") return Qt.rgba(Theme.colors.danger.r, Theme.colors.danger.g, Theme.colors.danger.b, 0.55)
                if (level === "warning") return Qt.rgba(Theme.colors.warning.r, Theme.colors.warning.g, Theme.colors.warning.b, 0.55)
                if (level === "success") return Qt.rgba(Theme.colors.success.r, Theme.colors.success.g, Theme.colors.success.b, 0.55)
                return Theme.colors.borderStrong
            }

            readonly property color accent: {
                if (level === "error") return Theme.colors.danger
                if (level === "warning") return Theme.colors.warning
                if (level === "success") return Theme.colors.success
                return Theme.colors.accent
            }
            readonly property string iconName: {
                if (level === "error") return "error"
                if (level === "warning") return "warning"
                if (level === "success") return "check_circle"
                return "info"
            }

            opacity: 0
            Component.onCompleted: opacity = 1
            Behavior on opacity {
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }

            RowLayout {
                id: toastRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 9

                Icon {
                    name: toast.iconName
                    size: 18
                    color: toast.accent
                    Layout.alignment: Qt.AlignVCenter
                }
                Text {
                    Layout.fillWidth: true
                    text: toast.message
                    color: Theme.colors.text
                    font.family: Theme.fontText
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    Layout.alignment: Qt.AlignVCenter
                }
                IconButton {
                    dense: true
                    iconName: "close"
                    tooltip: qsTr("tooltip.dismiss")
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: root.removeAt(toast.index)
                }
            }

            Timer {
                interval: toast.level === "error" ? 5200 : 3600
                running: true
                onTriggered: root.removeAt(toast.index)
            }
        }
    }
}
