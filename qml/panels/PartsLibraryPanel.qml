import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Rectangle {
    id: root

    property bool overlay: false
    property string category: "all"
    property string searchText: ""
    signal partAdded(string partId)
    signal closeRequested()

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: Theme.colors.border
    clip: true

    readonly property var categories: [
        { value: "all", label: qsTr("category.all") },
        { value: "output", label: qsTr("category.output") },
        { value: "input", label: qsTr("category.input") },
        { value: "passive", label: qsTr("category.passive") },
        { value: "display", label: qsTr("category.display") },
        { value: "motion", label: qsTr("category.motion") },
        { value: "sensor", label: qsTr("category.sensor") }
    ]

    function matches(part) {
        if (category !== "all" && part.category !== category)
            return false
        var q = searchText.trim().toLowerCase()
        if (q.length === 0)
            return true
        var name = qsTr(part.nameKey).toLowerCase()
        var desc = qsTr(part.descKey).toLowerCase()
        return name.indexOf(q) >= 0 || desc.indexOf(q) >= 0 || part.id.toLowerCase().indexOf(q) >= 0
    }

    readonly property var allParts: Library.parts
    readonly property var filteredParts: allParts.filter(matches)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 12
            Layout.topMargin: 14
            Layout.bottomMargin: 8
            spacing: 8
            Icon { name: "widgets"; size: 18; color: Theme.colors.accent }
            Text {
                Layout.fillWidth: true
                text: qsTr("workbench.parts")
                color: Theme.colors.text
                font.family: Theme.fontDisplay
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
            Badge {
                text: String(root.filteredParts.length)
                tone: "neutral"
                mono: true
                height: 22
            }
            IconButton {
                visible: root.overlay
                dense: true
                iconName: "close"
                tooltip: qsTr("common.close")
                onClicked: root.closeRequested()
            }
        }

        StyledTextField {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 8
            dense: true
            leadingIcon: "search"
            placeholderText: qsTr("workbench.partsSearch")
            text: root.searchText
            onTextChanged: root.searchText = text
        }

        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 10
            spacing: 6

            Repeater {
                model: root.categories
                delegate: Rectangle {
                    id: chip
                    required property var modelData
                    readonly property bool active: root.category === modelData.value
                    implicitWidth: chipText.implicitWidth + 20
                    implicitHeight: 28
                    radius: 9
                    color: active ? Theme.colors.accentSoft : (chipHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt)
                    border.width: 1
                    border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.4) : Theme.colors.border
                    Text {
                        id: chipText
                        anchors.centerIn: parent
                        text: chip.modelData.label
                        color: chip.active ? Theme.colors.accent : Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        font.weight: chip.active ? Font.DemiBold : Font.Medium
                    }
                    HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.category = chip.modelData.value }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.colors.border
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            clip: true
            spacing: 4
            model: root.filteredParts
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Rectangle {
                id: partRow
                required property var modelData
                width: list.width
                height: 74
                radius: 12
                color: rowHover.hovered ? Theme.colors.surfaceHover : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10

                    Rectangle {
                        width: 56
                        height: 48
                        radius: 11
                        color: Theme.colors.surfaceAlt
                        border.width: 1
                        border.color: Theme.colors.border
                        PartGlyph {
                            anchors.centerIn: parent
                            width: 48
                            height: 38
                            glyph: partRow.modelData.glyph
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: qsTr(partRow.modelData.nameKey)
                            color: Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr(partRow.modelData.descKey)
                            color: Theme.colors.textMuted
                            font.family: Theme.fontText
                            font.pixelSize: 11
                            lineHeight: 1.2
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            spacing: 5
                            Icon { name: "hub"; size: 12; color: Theme.colors.textMuted }
                            Text {
                                text: qsTr("library.pinCount").arg(partRow.modelData.pins.length)
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 11
                            }
                        }
                    }

                    AppButton {
                        dense: true
                        iconOnly: true
                        iconName: "add"
                        variant: "soft"
                        tooltip: qsTr("tooltip.addPart").arg(qsTr(partRow.modelData.nameKey))
                        onClicked: root.partAdded(partRow.modelData.id)
                    }
                }

                HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
            }
        }

        Rectangle {
            visible: root.filteredParts.length === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "transparent"
            Column {
                anchors.centerIn: parent
                spacing: 8
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "search"; size: 28; color: Theme.colors.textMuted }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("workbench.partsEmpty")
                    color: Theme.colors.textSecondary
                    font.family: Theme.fontText
                    font.pixelSize: 13
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.colors.border
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 9
            Layout.bottomMargin: 11
            spacing: 8
            Icon { name: "drag_pan"; size: 15; color: Theme.colors.textMuted }
            Text {
                Layout.fillWidth: true
                text: qsTr("workbench.dragHint")
                color: Theme.colors.textMuted
                font.family: Theme.fontText
                font.pixelSize: 11
                wrapMode: Text.Wrap
                lineHeight: 1.2
            }
        }
    }
}
