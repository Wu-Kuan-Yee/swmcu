import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "../components"

Item {
    id: page

    signal loadExampleRequested(string id)
    signal navigateRequested(string page)

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180
    property var activeItem: Firmware.activeItem
    property bool hasActive: Firmware.activeId.length > 0 && activeItem && activeItem.id !== undefined
    property bool activeMatchesBoard: hasActive && activeItem.boardId === Editor.boardId
    property bool activeIsBuiltin: hasActive && activeItem.source === "builtin"
    property string flashState: Firmware.flashState
    property bool flashBusy: Firmware.busy
    property bool flashError: Firmware.flashState === "error"
    property bool flashDone: Firmware.flashState === "done"
    readonly property int importedCount: Firmware.items.filter(function(it) { return it.source !== "builtin" }).length

    readonly property var currentBoard: Library.board(Editor.boardId)
    readonly property color marginColor: Theme.colors.canvas

    function formatBytes(n) {
        if (n === undefined || n === null)
            return "—"
        if (n < 1024)
            return n + " B"
        if (n < 1024 * 1024)
            return (n / 1024).toFixed(1) + " KB"
        return (n / (1024 * 1024)).toFixed(2) + " MB"
    }

    function formatHex(v) {
        if (v === undefined || v === null)
            return "—"
        return "0x" + Number(v).toString(16).toUpperCase()
    }

    function statusText() {
        switch (Firmware.flashState) {
        case "erasing": return qsTr("firmware.status.erasing")
        case "writing": return qsTr("firmware.status.writing")
        case "verifying": return qsTr("firmware.status.verifying")
        case "done": return qsTr("firmware.status.done")
        case "error": return qsTr("firmware.status.error")
        default: return qsTr("firmware.status.idle")
        }
    }

    function statusTone() {
        if (Firmware.flashState === "done") return "success"
        if (Firmware.flashState === "error") return "danger"
        if (Firmware.busy) return "accent"
        return "neutral"
    }

    function stateIcon() {
        if (Firmware.flashState === "done") return "check_circle"
        if (Firmware.flashState === "error") return "error"
        if (Firmware.busy) return "bolt"
        return "memory"
    }

    function badgeKey(source) {
        if (source === "embedded")
            return "firmware.badge.project"
        return "firmware.badge." + source
    }

    function importUrl(url) {
        var err = Firmware.importFirmware(url, Editor.boardId, "", 0)
        if (err && err.length > 0) {
            App.notify(err, "error")
            return false
        }
        App.notify(qsTr("firmware.imported.success"), "success")
        return true
    }

    function flashActive() {
        if (!page.hasActive)
            return
        if (page.activeIsBuiltin && !page.activeMatchesBoard) {
            page.loadExampleRequested(page.activeItem.projectId)
            return
        }
        Firmware.flashSelected()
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
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                Layout.topMargin: page.compact ? 16 : 24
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
                            Icon { anchors.centerIn: parent; name: "memory"; size: 20; color: Theme.colors.accent }
                        }
                        Text {
                            text: qsTr("firmware.title")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: page.compact ? 24 : 30
                            font.weight: Font.Bold
                            font.letterSpacing: -0.4
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("firmware.subtitle")
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: page.compact ? 13 : 14
                        wrapMode: Text.Wrap
                        lineHeight: 1.35
                    }
                }

                Rectangle {
                    visible: !page.compact
                    implicitHeight: 38
                    implicitWidth: boardChipRow.implicitWidth + 22
                    radius: 11
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border
                    RowLayout {
                        id: boardChipRow
                        anchors.centerIn: parent
                        spacing: 7
                        Icon { name: "developer_board"; size: 16; color: Theme.colors.accent }
                        ColumnLayout {
                            spacing: 0
                            Text {
                                text: qsTr("firmware.details.target")
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 10
                            }
                            Text {
                                text: page.currentBoard.nameKey ? qsTr(page.currentBoard.nameKey) : Editor.boardId
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }

            // Upload + selected firmware -------------------------------------
            GridLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                columns: page.compact ? 1 : 2
                columnSpacing: 14
                rowSpacing: 14

                // Upload card
                Rectangle {
                    id: dropCard
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(page.compact ? 196 : 222, uploadCol.implicitHeight + 40)
                    radius: Theme.radiusLarge
                    color: dropArea.containsDrag ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.10)
                                                 : Theme.colors.surface
                    border.width: dropArea.containsDrag ? 2 : 1
                    border.color: dropArea.containsDrag ? Theme.colors.accent : Theme.colors.border

                    DropArea {
                        id: dropArea
                        anchors.fill: parent
                        keys: ["text/uri-list"]

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 10
                            radius: Theme.radiusLarge - 5
                            color: "transparent"
                            border.width: 1
                            border.color: Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.22)
                        }

                        onDropped: function(drop) {
                            if (drop.hasUrls && drop.urls.length > 0)
                                page.importUrl(drop.urls[0])
                        }
                    }

                    ColumnLayout {
                        id: uploadCol
                        anchors.fill: parent
                        anchors.margins: page.compact ? 18 : 22
                        spacing: 9

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Rectangle {
                                width: 42
                                height: 42
                                radius: 13
                                color: Theme.colors.accentSoft
                                Icon {
                                    anchors.centerIn: parent
                                    name: dropArea.containsDrag ? "file_upload" : "upload_file"
                                    size: 22
                                    color: Theme.colors.accent
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Text {
                                    text: dropArea.containsDrag ? qsTr("firmware.dropTitle") : qsTr("firmware.upload.title")
                                    color: Theme.colors.text
                                    font.family: Theme.fontDisplay
                                    font.pixelSize: 17
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    text: dropArea.containsDrag ? qsTr("firmware.dropBody") : qsTr("firmware.upload.formats")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("firmware.upload.body")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            lineHeight: 1.4
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            AppButton {
                                iconName: "folder_open"
                                text: qsTr("firmware.upload.browse")
                                variant: "primary"
                                onClicked: firmwareDialog.open()
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("firmware.imported.hint")
                                color: Theme.colors.textMuted
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                wrapMode: Text.Wrap
                                lineHeight: 1.25
                            }
                        }
                    }
                }

                // Selected image + flash card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(page.compact ? 190 : 222, selCol.implicitHeight + 38)
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: page.hasActive ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.36)
                                                 : Theme.colors.border

                    ColumnLayout {
                        id: selCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: page.compact ? 18 : 20
                        spacing: 9

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Icon { name: "deployed_code"; size: 17; color: Theme.colors.accent }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("firmware.active.title")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Badge {
                                visible: page.hasActive
                                text: page.hasActive ? qsTr(page.badgeKey(page.activeItem.source)) : ""
                                tone: "neutral"
                                height: 21
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: !page.hasActive
                            text: qsTr("firmware.active.none")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 13
                            Layout.topMargin: 8
                        }

                        ColumnLayout {
                            visible: page.hasActive
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: page.hasActive ? (page.activeItem.nameKey ? qsTr(page.activeItem.nameKey) : page.activeItem.name) : ""
                                color: Theme.colors.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Badge {
                                    text: page.hasActive ? (Library.board(page.activeItem.boardId).nameKey ? qsTr(Library.board(page.activeItem.boardId).nameKey) : page.activeItem.boardId) : ""
                                    tone: page.activeMatchesBoard ? "accent" : "warning"
                                    iconName: "developer_board"
                                    height: 23
                                }
                                Badge {
                                    text: page.hasActive ? String(page.activeItem.format || "") : ""
                                    tone: "neutral"
                                    mono: true
                                    height: 23
                                }
                                Badge {
                                    text: page.hasActive ? page.formatBytes(page.activeItem.size) : ""
                                    tone: "neutral"
                                    mono: true
                                    height: 23
                                }
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 14
                                rowSpacing: 4
                                Text { text: qsTr("firmware.details.crc"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11 }
                                Text { text: page.hasActive ? String(page.activeItem.crcHex || "—") : "—"; color: Theme.colors.text; font.family: Theme.fontMono; font.pixelSize: 11 }
                                Text { text: qsTr("firmware.details.address"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11 }
                                Text { text: page.hasActive ? page.formatHex(page.activeItem.loadAddress) : "—"; color: Theme.colors.text; font.family: Theme.fontMono; font.pixelSize: 11 }
                                Text { visible: page.hasActive && page.activeItem.hasEntry; text: qsTr("firmware.details.entry"); color: Theme.colors.textMuted; font.family: Theme.fontText; font.pixelSize: 11 }
                                Text { visible: page.hasActive && page.activeItem.hasEntry; text: page.hasActive ? page.formatHex(page.activeItem.entry) : "—"; color: Theme.colors.text; font.family: Theme.fontMono; font.pixelSize: 11 }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                AppButton {
                                    Layout.fillWidth: true
                                    iconName: page.activeIsBuiltin && !page.activeMatchesBoard ? "rocket_launch" : "bolt"
                                    text: page.activeIsBuiltin && !page.activeMatchesBoard ? qsTr("firmware.openDemo") : qsTr("firmware.flash")
                                    variant: "primary"
                                    enabled: page.hasActive && !Firmware.busy
                                    onClicked: page.flashActive()
                                }
                                AppButton {
                                    visible: page.hasActive && page.flashDone
                                    iconName: "view_in_ar"
                                    text: qsTr("nav.workbench")
                                    variant: "secondary"
                                    onClicked: page.navigateRequested("workbench")
                                }
                            }

                            Row {
                                visible: page.hasActive && page.activeItem.source === "builtin" && !page.activeMatchesBoard
                                spacing: 5
                                Icon { name: "info"; size: 13; color: Theme.colors.warning; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    text: qsTr("firmware.imported.badTarget")
                                    color: Theme.colors.warning
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }

                        // Progress / status
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            spacing: 5
                            visible: Firmware.flashState !== "idle" || Firmware.busy

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Icon {
                                    name: page.stateIcon()
                                    size: 15
                                    color: page.flashState === "error" ? Theme.colors.danger
                                           : page.flashState === "done" ? Theme.colors.success
                                           : Theme.colors.accent
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: page.statusText()
                                    color: page.flashState === "error" ? Theme.colors.danger
                                           : page.flashState === "done" ? Theme.colors.success : Theme.colors.text
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    visible: Firmware.busy || page.flashDone
                                    text: Math.round(Firmware.flashProgress * 100) + "%"
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 6
                                radius: 3
                                color: Theme.colors.surfaceAlt
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, Firmware.flashProgress))
                                    height: parent.height
                                    radius: 3
                                    color: page.flashState === "error" ? Theme.colors.danger
                                           : page.flashState === "done" ? Theme.colors.success : Theme.colors.accent
                                    Behavior on width {
                                        enabled: !App.reduceMotion
                                        NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                                    }
                                }
                            }
                            Text {
                                visible: page.flashError && Firmware.lastError.length > 0
                                Layout.fillWidth: true
                                text: Firmware.lastError
                                color: Theme.colors.danger
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }

            // Built-in labs ---------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { name: "rocket_launch"; size: 18; color: Theme.colors.accent }
                    Text {
                        text: qsTr("firmware.builtin.title")
                        color: Theme.colors.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: !page.compact
                        text: qsTr("firmware.builtin.subtitle")
                        color: Theme.colors.textMuted
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.maximumWidth: 520
                    }
                }
                Text {
                    visible: page.compact
                    Layout.fillWidth: true
                    text: qsTr("firmware.builtin.subtitle")
                    color: Theme.colors.textMuted
                    font.family: Theme.fontText
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    lineHeight: 1.3
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: page.compact ? 1 : 2
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: Firmware.items.filter(function(it) { return it.source === "builtin" })
                        delegate: Rectangle {
                            id: builtinCard
                            required property var modelData
                            readonly property bool active: Firmware.activeId === modelData.id
                            readonly property bool matches: modelData.boardId === Editor.boardId
                            Layout.fillWidth: true
                            implicitHeight: builtinCol.implicitHeight + 32
                            radius: Theme.radiusLarge
                            color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.07)
                                          : (cardHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surface)
                            border.width: 1
                            border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.5)
                                                 : Theme.colors.border

                            ColumnLayout {
                                id: builtinCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 9
                                    Rectangle {
                                        width: 38
                                        height: 38
                                        radius: 11
                                        color: Theme.colors.accentSoft
                                        Icon { anchors.centerIn: parent; name: "memory"; size: 20; color: Theme.colors.accent }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1
                                        Text {
                                            Layout.fillWidth: true
                                            text: builtinCard.modelData.nameKey ? qsTr(builtinCard.modelData.nameKey) : builtinCard.modelData.name
                                            color: Theme.colors.text
                                            font.family: Theme.fontText
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: {
                                                var b = Library.board(builtinCard.modelData.boardId)
                                                return b.nameKey ? qsTr(b.nameKey) : builtinCard.modelData.boardId
                                            }
                                            color: Theme.colors.textMuted
                                            font.family: Theme.fontText
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Badge {
                                        text: String(builtinCard.modelData.arch || "").toUpperCase()
                                        tone: builtinCard.modelData.arch === "arm" ? "accent" : (builtinCard.modelData.arch === "riscv" ? "warning" : "info")
                                        mono: true
                                        height: 21
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: builtinCard.modelData.descKey ? qsTr(builtinCard.modelData.descKey) : ""
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    lineHeight: 1.35
                                    wrapMode: Text.Wrap
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        text: String(builtinCard.modelData.format || "") + " · " + page.formatBytes(builtinCard.modelData.size)
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                    }
                                    Item { Layout.fillWidth: true }
                                    AppButton {
                                        dense: true
                                        iconName: builtinCard.matches ? "bolt" : "rocket_launch"
                                        text: builtinCard.matches ? qsTr("firmware.flash") : qsTr("firmware.openDemo")
                                        variant: builtinCard.matches ? "primary" : "soft"
                                        enabled: !Firmware.busy
                                        onClicked: {
                                            if (builtinCard.matches) {
                                                Firmware.selectFirmware(builtinCard.modelData.id)
                                                Firmware.flashSelected()
                                            } else {
                                                page.loadExampleRequested(builtinCard.modelData.projectId)
                                            }
                                        }
                                    }
                                }
                            }

                            HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: Firmware.selectFirmware(builtinCard.modelData.id) }
                        }
                    }
                }
            }

            // Imported firmware ------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { name: "upload_file"; size: 18; color: Theme.colors.accent }
                    Text {
                        text: qsTr("firmware.imported.title")
                        color: Theme.colors.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Badge {
                        visible: importedCount > 0
                        text: String(importedCount)
                        tone: "neutral"
                        mono: true
                        height: 21
                    }
                }

                Rectangle {
                    visible: importedCount === 0
                    Layout.fillWidth: true
                    implicitHeight: 86
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 10
                        Icon { name: "info"; size: 18; color: Theme.colors.textMuted }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("firmware.imported.empty")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            lineHeight: 1.35
                        }
                        AppButton {
                            dense: true
                            iconName: "folder_open"
                            text: qsTr("common.browse")
                            variant: "secondary"
                            onClicked: firmwareDialog.open()
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: importedCount > 0

                    Repeater {
                        model: Firmware.items.filter(function(it) { return it.source !== "builtin" })
                        delegate: Rectangle {
                            id: importedCard
                            required property var modelData
                            readonly property bool active: Firmware.activeId === modelData.id
                            Layout.fillWidth: true
                            implicitHeight: importedRow.implicitHeight + 24
                            radius: 14
                            color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.07)
                                          : (importedHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surface)
                            border.width: 1
                            border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.5)
                                                 : Theme.colors.border

                            RowLayout {
                                id: importedRow
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 14
                                anchors.rightMargin: 10
                                spacing: 10

                                Rectangle {
                                    width: 38
                                    height: 38
                                    radius: 11
                                    color: Theme.colors.surfaceAlt
                                    Icon { anchors.centerIn: parent; name: "description"; size: 19; color: Theme.colors.textSecondary }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Text {
                                            Layout.fillWidth: true
                                            text: importedCard.modelData.name
                                            color: Theme.colors.text
                                            font.family: Theme.fontMono
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideMiddle
                                        }
                                        Badge {
                                            text: qsTr(page.badgeKey(importedCard.modelData.source))
                                            tone: "neutral"
                                            height: 20
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: String(importedCard.modelData.format || "") + " · " + page.formatBytes(importedCard.modelData.size)
                                              + " · " + String(importedCard.modelData.crcHex || "")
                                              + " · " + (Library.board(importedCard.modelData.boardId).nameKey ? qsTr(Library.board(importedCard.modelData.boardId).nameKey) : importedCard.modelData.boardId)
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                                AppButton {
                                    dense: true
                                    iconName: "bolt"
                                    text: qsTr("firmware.flash")
                                    variant: "primary"
                                    enabled: !Firmware.busy
                                    onClicked: {
                                        Firmware.selectFirmware(importedCard.modelData.id)
                                        Firmware.flashSelected()
                                    }
                                }
                                IconButton {
                                    visible: importedCard.modelData.source === "imported"
                                    dense: true
                                    iconName: "delete"
                                    tooltip: qsTr("firmware.remove")
                                    onClicked: Firmware.removeFirmware(importedCard.modelData.id)
                                }
                            }

                            HoverHandler { id: importedHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: Firmware.selectFirmware(importedCard.modelData.id) }
                        }
                    }
                }
            }

            // Flash notes ------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                Layout.bottomMargin: 28
                implicitHeight: footerRow.implicitHeight + 28
                radius: Theme.radiusLarge
                color: Theme.colors.surfaceAlt
                border.width: 1
                border.color: Theme.colors.border

                RowLayout {
                    id: footerRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 12

                    Rectangle {
                        width: 36
                        height: 36
                        radius: 11
                        color: Theme.colors.accentSoft
                        Icon { anchors.centerIn: parent; name: "tips_and_updates"; size: 18; color: Theme.colors.accent }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: qsTr("firmware.footer.title")
                            color: Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("firmware.footer.body")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            lineHeight: 1.35
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: firmwareDialog
        title: qsTr("firmware.upload.browse")
        fileMode: FileDialog.OpenFile
        nameFilters: [
            "Firmware (*.hex *.bin *.elf *.uf2)",
            "Intel HEX (*.hex)", "Raw binary (*.bin)", "ELF (*.elf)", "UF2 (*.uf2)", "All files (*)"
        ]
        onAccepted: page.importUrl(selectedFile)
    }
}
