import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    signal loadExampleRequested(string id)
    signal newProjectRequested(string boardId)
    signal navigateRequested(string page)

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180
    property string searchText: ""
    property string category: "all"

    readonly property var categories: [
        { value: "all", label: qsTr("category.all") },
        { value: "output", label: qsTr("category.output") },
        { value: "input", label: qsTr("category.input") },
        { value: "passive", label: qsTr("category.passive") },
        { value: "display", label: qsTr("category.display") },
        { value: "motion", label: qsTr("category.motion") },
        { value: "sensor", label: qsTr("category.sensor") }
    ]

    function boardMatches(board) {
        var q = searchText.trim().toLowerCase()
        if (q.length === 0)
            return true
        return qsTr(board.nameKey).toLowerCase().indexOf(q) >= 0
            || qsTr(board.descKey).toLowerCase().indexOf(q) >= 0
            || (board.mcu || "").toLowerCase().indexOf(q) >= 0
    }

    function partMatches(part) {
        if (category !== "all" && part.category !== category)
            return false
        var q = searchText.trim().toLowerCase()
        if (q.length === 0)
            return true
        return qsTr(part.nameKey).toLowerCase().indexOf(q) >= 0
            || qsTr(part.descKey).toLowerCase().indexOf(q) >= 0
            || part.id.toLowerCase().indexOf(q) >= 0
    }

    readonly property var filteredBoards: Library.boards.filter(boardMatches)
    readonly property var filteredParts: Library.parts.filter(partMatches)
    readonly property bool showBoards: category === "all" && filteredBoards.length > 0

    function addPart(partId) {
        var part = Library.part(partId)
        if (!part || !part.id)
            return
        var n = Editor.components.rowCount()
        var x = 2.8 + (n % 3) * 1.95
        var z = -0.6 + Math.floor((n % 9) / 3) * 1.95
        if (App.snapToGrid) {
            x = Math.round(x / 0.25) * 0.25
            z = Math.round(z / 0.25) * 0.25
        }
        Editor.addComponent(partId, x, z)
        App.notify(qsTr("library.added").arg(qsTr(part.nameKey)), "success")
        page.navigateRequested("workbench")
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.colors.canvas
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded

        ColumnLayout {
            width: scroll.availableWidth
            spacing: page.compact ? 14 : 18

            // Header ---------------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                Layout.topMargin: page.compact ? 16 : 24
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        RowLayout {
                            spacing: 9
                            Rectangle {
                                width: 36
                                height: 36
                                radius: 11
                                color: Theme.colors.accentSoft
                                Icon { anchors.centerIn: parent; name: "category"; size: 20; color: Theme.colors.accent }
                            }
                            Text {
                                text: qsTr("library.title")
                                color: Theme.colors.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: page.compact ? 24 : 30
                                font.weight: Font.Bold
                                font.letterSpacing: -0.4
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("library.subtitle")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: page.compact ? 13 : 14
                            wrapMode: Text.Wrap
                            lineHeight: 1.35
                        }
                    }
                    StyledTextField {
                        visible: !page.compact
                        Layout.preferredWidth: 290
                        Layout.alignment: Qt.AlignBottom
                        leadingIcon: "search"
                        placeholderText: qsTr("library.search")
                        text: page.searchText
                        onTextChanged: page.searchText = text
                    }
                }

                StyledTextField {
                    visible: page.compact
                    Layout.fillWidth: true
                    leadingIcon: "search"
                    placeholderText: qsTr("library.search")
                    text: page.searchText
                    onTextChanged: page.searchText = text
                }
            }

            // MCU boards -----------------------------------------------------
            ColumnLayout {
                visible: page.showBoards
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { name: "developer_board"; size: 18; color: Theme.colors.accent }
                    Text {
                        text: qsTr("library.boards")
                        color: Theme.colors.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: !page.compact
                        text: qsTr("library.boardHint")
                        color: Theme.colors.textMuted
                        font.family: Theme.fontText
                        font.pixelSize: 12
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: page.width >= 1240 ? 4 : (page.width >= 900 ? 3 : (page.width >= 600 ? 2 : 1))
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: page.filteredBoards
                        delegate: Rectangle {
                            id: boardCard
                            required property var modelData
                            readonly property bool current: Editor.boardId === modelData.id
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: boardCol.implicitHeight + 30
                            radius: Theme.radiusLarge
                            color: Theme.colors.surface
                            border.width: 1
                            border.color: boardCard.current ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.55)
                                                           : Theme.colors.border

                            ColumnLayout {
                                id: boardCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 15
                                spacing: 9

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Rectangle {
                                        width: 76
                                        height: 58
                                        radius: 13
                                        color: Theme.colors.surfaceAlt
                                        border.width: 1
                                        border.color: Theme.colors.border
                                        PartGlyph {
                                            anchors.centerIn: parent
                                            width: 64
                                            height: 48
                                            glyph: "board"
                                            accent: boardCard.modelData.accent || Theme.colors.accent
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr(boardCard.modelData.nameKey)
                                            color: Theme.colors.text
                                            font.family: Theme.fontText
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                            wrapMode: Text.Wrap
                                        }
                                        Text {
                                            text: boardCard.modelData.mcu
                                            color: Theme.colors.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 11
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    Badge {
                                        text: String(boardCard.modelData.arch || "").toUpperCase()
                                        tone: boardCard.modelData.arch === "arm" ? "accent" : (boardCard.modelData.arch === "riscv" ? "warning" : "info")
                                        mono: true
                                        height: 21
                                    }
                                    Badge {
                                        text: boardCard.modelData.core || ""
                                        tone: "neutral"
                                        height: 21
                                    }
                                    Badge {
                                        visible: boardCard.current
                                        text: qsTr("board.selected")
                                        tone: "success"
                                        dot: true
                                        height: 21
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr(boardCard.modelData.descKey)
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    lineHeight: 1.35
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 4
                                    elide: Text.ElideRight
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        Layout.fillWidth: true
                                        text: Math.round(boardCard.modelData.clockHz / 1e6) + " MHz · "
                                              + Math.round(boardCard.modelData.flashSize / 1024) + " KB · "
                                              + Math.round(boardCard.modelData.sramSize / 1024) + " KB"
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    AppButton {
                                        dense: true
                                        Layout.fillWidth: true
                                        iconName: "rocket_launch"
                                        text: qsTr("board.useDemo")
                                        variant: "primary"
                                        onClicked: page.loadExampleRequested(boardCard.modelData.defaultProject)
                                    }
                                    AppButton {
                                        dense: true
                                        iconName: "note_add"
                                        text: qsTr("board.blankProject")
                                        variant: "secondary"
                                        onClicked: page.newProjectRequested(boardCard.modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Parts & modules -------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { name: "widgets"; size: 18; color: Theme.colors.accent }
                    Text {
                        text: qsTr("library.parts")
                        color: Theme.colors.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Badge {
                        text: String(page.filteredParts.length)
                        tone: "neutral"
                        mono: true
                        height: 22
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: page.categories
                        delegate: Rectangle {
                            id: catChip
                            required property var modelData
                            readonly property bool active: page.category === modelData.value
                            implicitWidth: catText.implicitWidth + 20
                            implicitHeight: 30
                            radius: 9
                            color: active ? Theme.colors.accentSoft : (catHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surface)
                            border.width: 1
                            border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.42) : Theme.colors.border
                            Text {
                                id: catText
                                anchors.centerIn: parent
                                text: catChip.modelData.label
                                color: catChip.active ? Theme.colors.accent : Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 12
                                font.weight: catChip.active ? Font.DemiBold : Font.Medium
                            }
                            HoverHandler { id: catHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.category = catChip.modelData.value }
                        }
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: page.width >= 1240 ? 4 : (page.width >= 900 ? 3 : (page.width >= 600 ? 2 : 1))
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: page.filteredParts
                        delegate: Rectangle {
                            id: partCard
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: partCol.implicitHeight + 28
                            radius: Theme.radiusLarge
                            color: partHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surface
                            border.width: 1
                            border.color: Theme.colors.border

                            ColumnLayout {
                                id: partCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Rectangle {
                                        width: 66
                                        height: 54
                                        radius: 12
                                        color: Theme.colors.surfaceAlt
                                        border.width: 1
                                        border.color: Theme.colors.border
                                        PartGlyph {
                                            anchors.centerIn: parent
                                            width: 56
                                            height: 44
                                            glyph: partCard.modelData.glyph
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr(partCard.modelData.nameKey)
                                            color: Theme.colors.text
                                            font.family: Theme.fontText
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: qsTr("library.pinCount").arg(partCard.modelData.pins.length)
                                                + " · " + qsTr("category." + partCard.modelData.category)
                                            color: Theme.colors.textMuted
                                            font.family: Theme.fontText
                                            font.pixelSize: 11
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr(partCard.modelData.descKey)
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    lineHeight: 1.35
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 3
                                    elide: Text.ElideRight
                                }

                                AppButton {
                                    Layout.fillWidth: true
                                    dense: true
                                    iconName: "add"
                                    text: qsTr("library.add")
                                    variant: "soft"
                                    tooltip: qsTr("tooltip.addPart").arg(qsTr(partCard.modelData.nameKey))
                                    onClicked: page.addPart(partCard.modelData.id)
                                }
                            }

                            HoverHandler { id: partHover; cursorShape: Qt.PointingHandCursor }
                        }
                    }
                }

                // Empty state
                Rectangle {
                    visible: page.filteredParts.length === 0
                    Layout.fillWidth: true
                    implicitHeight: 140
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border
                    Column {
                        anchors.centerIn: parent
                        spacing: 7
                        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "search"; size: 28; color: Theme.colors.textMuted }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("library.empty")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("library.emptyHint")
                            color: Theme.colors.textMuted
                            font.family: Theme.fontText
                            font.pixelSize: 12
                        }
                    }
                }
            }

            Item { implicitHeight: 22 }
        }
    }
}
