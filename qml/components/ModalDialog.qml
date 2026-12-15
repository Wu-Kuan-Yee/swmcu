import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root

    property string message: ""
    property string confirmText: qsTr("common.confirm")
    property string cancelText: qsTr("common.cancel")
    property bool danger: false
    property string iconName: "warning"

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(440, parent ? parent.width - 48 : 440)
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    padding: 0

    background: Rectangle {
        color: Theme.colors.surfaceElevated
        radius: Theme.radiusXLarge
        border.width: 1
        border.color: Theme.colors.borderStrong
    }

    contentItem: ColumnLayout {
        spacing: 0
        Item { implicitHeight: 22 }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            spacing: 14
            Rectangle {
                width: 42
                height: 42
                radius: 13
                color: root.danger ? Theme.colors.dangerSoft : Theme.colors.accentSoft
                Icon {
                    anchors.centerIn: parent
                    name: root.iconName
                    size: 22
                    color: root.danger ? Theme.colors.danger : Theme.colors.accent
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    text: root.title
                    color: Theme.colors.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: 19
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                Text {
                    text: root.message
                    color: Theme.colors.textSecondary
                    font.family: Theme.fontText
                    font.pixelSize: 13
                    lineHeight: 1.35
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
        Item { implicitHeight: 24 }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 22
            spacing: 10
            Item { Layout.fillWidth: true }
            AppButton {
                text: root.cancelText
                variant: "ghost"
                onClicked: root.reject()
            }
            AppButton {
                text: root.confirmText
                variant: root.danger ? "danger" : "primary"
                iconName: root.danger ? "delete" : "check"
                onClicked: {
                    root.accept()
                }
            }
        }
    }
}
