import QtQuick
import QtQuick.Layouts

// Labelled slider for numeric part properties with live editing hooks.
Item {
    id: root

    property string label: ""
    property real propertyValue: 0
    property real from: 0
    property real to: 1
    property real stepSize: 0.01
    property string unit: ""
    property int decimals: 2
    property bool percent: false
    signal edited(real value)
    signal editStarted()
    signal editFinished()

    implicitHeight: 62
    implicitWidth: 200

    ColumnLayout {
        anchors.fill: parent
        spacing: 4

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: root.label
                color: Theme.colors.textSecondary
                font.family: Theme.fontText
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                text: root.percent ? Math.round(root.propertyValue * 100) + "%"
                                   : root.propertyValue.toFixed(root.decimals) + (root.unit.length > 0 ? " " + root.unit : "")
                color: Theme.colors.text
                font.family: Theme.fontMono
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }

        AppSlider {
            id: slider
            Layout.fillWidth: true
            enabled: root.enabled
            from: root.from
            to: root.to
            stepSize: root.stepSize
            value: root.propertyValue
            Binding {
                target: slider
                property: "value"
                value: root.propertyValue
                when: !slider.pressed
                restoreMode: Binding.RestoreNone
            }
            onPressedChanged: {
                if (pressed)
                    root.editStarted()
                else
                    root.editFinished()
            }
            onMoved: root.edited(value)
        }
    }
}
