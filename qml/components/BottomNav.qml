import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    property string currentPage: "workbench"
    signal navigate(string page)

    readonly property var items: [
        { page: "workbench", label: qsTr("nav.workbench"), icon: "view_in_ar" },
        { page: "firmware", label: qsTr("nav.firmware"), icon: "memory" },
        { page: "monitor", label: qsTr("nav.monitor"), icon: "monitoring" },
        { page: "library", label: qsTr("nav.library"), icon: "category" },
        { page: "settings", label: qsTr("nav.settings"), icon: "settings" }
    ]

    implicitHeight: 64
    height: 64
    color: Theme.colors.bg

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: Theme.colors.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 0

        Repeater {
            model: root.items
            delegate: Item {
                id: navCell
                required property var modelData
                readonly property bool active: root.currentPage === modelData.page
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    width: 24
                    height: 3
                    radius: 2
                    color: Theme.colors.accent
                    opacity: navCell.active ? 1 : 0
                }

                Column {
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 2
                    spacing: 3
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 42
                        height: 28
                        radius: 10
                        color: navCell.active ? Theme.colors.accentSoft : "transparent"
                        Icon {
                            anchors.centerIn: parent
                            name: navCell.modelData.icon
                            size: 20
                            color: navCell.active ? Theme.colors.accent : Theme.colors.textMuted
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: navCell.modelData.label
                        color: navCell.active ? Theme.colors.accent : Theme.colors.textMuted
                        font.family: Theme.fontText
                        font.pixelSize: 11
                        font.weight: navCell.active ? Font.DemiBold : Font.Medium
                    }
                }

                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.navigate(navCell.modelData.page) }
            }
        }
    }
}
