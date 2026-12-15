import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../panels"

Item {
    id: page

    signal navigateRequested(string page)

    property bool expanded: width >= 1180
    property bool medium: width >= 760 && width < 1180
    property bool compact: width < 760
    property bool partsDrawerOpen: false
    property bool inspectorDrawerOpen: false
    property var sceneItem: sceneLoader.item

    readonly property var board: Library.board(Editor.boardId)
    readonly property var tools: [
        { value: "select", label: qsTr("workbench.tool.select"), icon: "near_me" },
        { value: "wire", label: qsTr("workbench.tool.wire"), icon: "cable" },
        { value: "solder", label: qsTr("workbench.tool.solder"), icon: "iron" },
        { value: "erase", label: qsTr("workbench.tool.erase"), icon: "cleaning_services" }
    ]

    function callScene(name, args) {
        var item = sceneLoader.item
        if (item && typeof item[name] === "function")
            item[name].apply(item, args || [])
    }
    function resetView() { callScene("resetView") }
    function setView(name) { callScene("setView", [name]) }
    function zoomBy(factor) { callScene("zoomBy", [factor]) }
    function orbitBy(dy, dp) { callScene("orbitBy", [dy, dp]) }
    function focusSelection() { callScene("focusSelection") }

    function formatCount(n) {
        var s = String(Math.round(n))
        var out = ""
        while (s.length > 3) {
            out = "," + s.slice(-3) + out
            s = s.slice(0, -3)
        }
        return s + out
    }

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
        partsDrawerOpen = false
    }

    readonly property string hintText: {
        var tool = Editor.tool
        if (tool === "wire") {
            if (Editor.wireStartKey.length > 0) {
                var parts = Editor.wireStartKey.split("|")
                var meta = Editor.pinMeta(parts[0], parts[1])
                if (meta && meta.valid) {
                    var nm = meta.componentNameKey ? qsTr(meta.componentNameKey) : String(parts[0])
                    return qsTr("workbench.tool.wireHintStart").arg(meta.label + " · " + nm)
                }
            }
            return qsTr("workbench.tool.wireHint")
        }
        if (tool === "solder")
            return qsTr("workbench.tool.solderHint")
        if (tool === "erase")
            return qsTr("workbench.tool.eraseHint")
        return qsTr("workbench.tool.selectHint")
    }
    readonly property string hintIcon: {
        if (Editor.tool === "wire") return "cable"
        if (Editor.tool === "solder") return "iron"
        if (Editor.tool === "erase") return "cleaning_services"
        return "near_me"
    }

    Connections {
        target: Editor
        function onSelectionChanged() {
            if (page.expanded)
                return
            if (Editor.selectedKind !== "" && Editor.tool === "select")
                page.inspectorDrawerOpen = true
            else if (Editor.selectedKind === "")
                page.inspectorDrawerOpen = false
        }
        function onToolChanged() {
            if (Editor.tool !== "select" && !page.expanded)
                page.inspectorDrawerOpen = false
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.colors.canvas
    }

    // ======================================================================
    // Main three-column layout
    // ======================================================================
    RowLayout {
        anchors.fill: parent
        anchors.margins: page.expanded ? 14 : (page.medium ? 12 : 0)
        spacing: page.expanded ? 12 : 0

        PartsLibraryPanel {
            visible: page.expanded
            Layout.preferredWidth: 268
            Layout.fillHeight: true
            onPartAdded: function(partId) { page.addPart(partId) }
        }

        Rectangle {
            id: stage
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: page.compact ? 0 : 20
            color: Theme.colors.bg
            border.width: page.compact ? 0 : 1
            border.color: Theme.colors.border
            clip: true

            Loader {
                id: sceneLoader
                anchors.fill: parent
                source: App.has3D ? "../workbench/WorkbenchView.qml" : "../workbench2d/WorkbenchView.qml"
                asynchronous: false
            }

            // Soft top and bottom fades keep overlays readable over the scene.
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 92
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(Theme.colors.bg.r, Theme.colors.bg.g, Theme.colors.bg.b, 0.72) }
                    GradientStop { position: 1.0; color: Qt.rgba(Theme.colors.bg.r, Theme.colors.bg.g, Theme.colors.bg.b, 0.0) }
                }
                z: 2
                enabled: false
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 104
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(Theme.colors.bg.r, Theme.colors.bg.g, Theme.colors.bg.b, 0.0) }
                    GradientStop { position: 1.0; color: Qt.rgba(Theme.colors.bg.r, Theme.colors.bg.g, Theme.colors.bg.b, 0.82) }
                }
                z: 2
                enabled: false
            }

            // ----------------------------------------------------------------
            // Tool palette (top-left)
            // ----------------------------------------------------------------
            Column {
                id: toolCluster
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.leftMargin: page.compact ? 10 : 14
                anchors.topMargin: page.compact ? 10 : 14
                spacing: 8
                z: 20

                Rectangle {
                    radius: 14
                    color: Theme.colors.glass
                    border.width: 1
                    border.color: Theme.colors.border
                    opacity: 0.97
                    implicitHeight: 46
                    implicitWidth: toolRow.implicitWidth + 12

                    Row {
                        id: toolRow
                        anchors.centerIn: parent
                        spacing: 2

                        Repeater {
                            model: page.tools
                            delegate: Rectangle {
                                id: toolButton
                                required property var modelData
                                readonly property bool active: Editor.tool === modelData.value
                                readonly property bool showLabel: stage.width >= 650 && !page.compact
                                width: showLabel ? toolContent.implicitWidth + 22 : 38
                                height: 36
                                radius: 10
                                color: active ? Theme.colors.surfaceElevated
                                              : (toolHover.hovered ? Theme.colors.surfaceHover : "transparent")
                                border.width: active ? 1 : 0
                                border.color: active ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.5) : "transparent"

                                Row {
                                    id: toolContent
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        name: toolButton.modelData.icon
                                        size: 18
                                        color: toolButton.active ? Theme.colors.accent : Theme.colors.textSecondary
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: toolButton.showLabel
                                        text: toolButton.modelData.label
                                        color: toolButton.active ? Theme.colors.text : Theme.colors.textSecondary
                                        font.family: Theme.fontText
                                        font.pixelSize: 12
                                        font.weight: toolButton.active ? Font.DemiBold : Font.Medium
                                    }
                                }

                                ToolTip.visible: toolHover.hovered && !toolButton.showLabel
                                ToolTip.text: toolButton.modelData.label + "  ·  " + ["V", "W", "S", "E"][toolButton.modelData.value === "select" ? 0 : toolButton.modelData.value === "wire" ? 1 : toolButton.modelData.value === "solder" ? 2 : 3]
                                ToolTip.delay: 450
                                HoverHandler { id: toolHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: Editor.setTool(toolButton.modelData.value) }
                            }
                        }
                    }
                }

                Rectangle {
                    radius: 12
                    color: Theme.colors.glass
                    border.width: 1
                    border.color: Theme.colors.border
                    opacity: 0.97
                    implicitHeight: 40
                    implicitWidth: miniRow.implicitWidth + 10

                    Row {
                        id: miniRow
                        anchors.centerIn: parent
                        spacing: 0

                        IconButton {
                            dense: true
                            iconName: "undo"
                            tooltip: qsTr("tooltip.undo")
                            enabled: Editor.canUndo
                            onClicked: Editor.undo()
                        }
                        IconButton {
                            dense: true
                            iconName: "redo"
                            tooltip: qsTr("tooltip.redo")
                            enabled: Editor.canRedo
                            onClicked: Editor.redo()
                        }
                        Rectangle {
                            visible: !page.expanded
                            width: 1
                            height: 20
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.colors.border
                        }
                        IconButton {
                            visible: !page.expanded
                            dense: true
                            iconName: "widgets"
                            tooltip: qsTr("workbench.parts")
                            active: page.partsDrawerOpen
                            onClicked: page.partsDrawerOpen = true
                        }
                        IconButton {
                            visible: !page.expanded
                            dense: true
                            iconName: "tune"
                            tooltip: qsTr("workbench.inspector")
                            active: page.inspectorDrawerOpen
                            onClicked: page.inspectorDrawerOpen = true
                        }
                        Rectangle {
                            width: 1
                            height: 20
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.colors.border
                        }
                        IconButton {
                            id: moreToolsButton
                            dense: true
                            iconName: "more_horiz"
                            tooltip: qsTr("workbench.toolbar.more")
                            onClicked: moreToolsPopup.open()
                        }
                    }
                }
            }

            // ----------------------------------------------------------------
            // Camera controls (top-right)
            // ----------------------------------------------------------------
            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.rightMargin: page.compact ? 10 : 14
                anchors.topMargin: page.compact ? 10 : 14
                radius: 13
                color: Theme.colors.glass
                border.width: 1
                border.color: Theme.colors.border
                opacity: 0.97
                implicitHeight: cameraCol.implicitHeight + 8
                implicitWidth: 40
                z: 20

                Column {
                    id: cameraCol
                    anchors.centerIn: parent
                    spacing: 0

                    IconButton {
                        dense: true
                        iconName: "360"
                        tooltip: qsTr("workbench.view.reset")
                        onClicked: page.resetView()
                    }
                    IconButton {
                        dense: true
                        iconName: "layers"
                        tooltip: qsTr("workbench.view.top")
                        onClicked: page.setView("top")
                    }
                    IconButton {
                        dense: true
                        iconName: "center_focus_strong"
                        tooltip: qsTr("workbench.view.focus")
                        enabled: Editor.selectedKind !== ""
                        onClicked: page.focusSelection()
                    }
                    Rectangle { width: 20; height: 1; color: Theme.colors.border; anchors.horizontalCenter: parent.horizontalCenter }
                    IconButton {
                        dense: true
                        iconName: "zoom_in"
                        tooltip: qsTr("workbench.view.zoomIn")
                        onClicked: page.zoomBy(0.86)
                    }
                    IconButton {
                        dense: true
                        iconName: "zoom_out"
                        tooltip: qsTr("workbench.view.zoomOut")
                        onClicked: page.zoomBy(1.16)
                    }
                }
            }

            // ----------------------------------------------------------------
            // Status banners (no firmware / fault / short circuit)
            // ----------------------------------------------------------------
            Rectangle {
                visible: Sim.state === "empty" || Sim.state === "fault"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: page.compact ? 64 : 16
                width: Math.min(page.compact ? parent.width - 20 : 440, parent.width - 20)
                height: bannerCol.implicitHeight + 24
                radius: 15
                color: Theme.colors.glass
                border.width: 1
                border.color: Sim.state === "fault" ? Qt.rgba(Theme.colors.danger.r, Theme.colors.danger.g, Theme.colors.danger.b, 0.5)
                                                   : Theme.colors.borderStrong
                opacity: 0.98
                z: 25

                ColumnLayout {
                    id: bannerCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 7

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 9
                        Rectangle {
                            width: 30
                            height: 30
                            radius: 9
                            color: Sim.state === "fault" ? Theme.colors.dangerSoft : Theme.colors.accentSoft
                            Icon {
                                anchors.centerIn: parent
                                name: Sim.state === "fault" ? "error" : "memory"
                                size: 17
                                color: Sim.state === "fault" ? Theme.colors.danger : Theme.colors.accent
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                text: Sim.state === "fault" ? qsTr("monitor.fault.title") : qsTr("sim.noFirmware")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                text: Sim.state === "fault" ? (Sim.faultMessage.length > 0 ? Sim.faultMessage : qsTr("sim.faultHint"))
                                                            : qsTr("sim.noFirmwareHint")
                                color: Theme.colors.textSecondary
                                font.family: Sim.state === "fault" ? Theme.fontMono : Theme.fontText
                                font.pixelSize: 11
                                wrapMode: Text.Wrap
                                lineHeight: 1.25
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Item { Layout.fillWidth: true }
                        AppButton {
                            visible: Sim.state === "fault"
                            dense: true
                            iconName: "restart_alt"
                            text: qsTr("sim.reset")
                            variant: "secondary"
                            onClicked: Sim.reset()
                        }
                        AppButton {
                            dense: true
                            iconName: "bolt"
                            text: qsTr("sim.flash")
                            variant: "primary"
                            onClicked: page.navigateRequested("firmware")
                        }
                    }
                }
            }

            // Short circuit chip
            Rectangle {
                visible: Sim.shortCircuit
                anchors.left: parent.left
                anchors.bottom: statusBar.top
                anchors.leftMargin: 14
                anchors.bottomMargin: 8
                height: 30
                width: scRow.implicitWidth + 22
                radius: 10
                color: Theme.colors.dangerSoft
                border.width: 1
                border.color: Qt.rgba(Theme.colors.danger.r, Theme.colors.danger.g, Theme.colors.danger.b, 0.45)
                z: 24

                Row {
                    id: scRow
                    anchors.centerIn: parent
                    spacing: 6
                    Icon { name: "warning"; size: 15; color: Theme.colors.danger; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: qsTr("sim.shortCircuit")
                        color: Theme.colors.danger
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            // ----------------------------------------------------------------
            // Hint pill (bottom-left above the status bar)
            // ----------------------------------------------------------------
            Rectangle {
                id: hintBar
                visible: !Sim.shortCircuit
                anchors.left: parent.left
                anchors.bottom: statusBar.top
                anchors.leftMargin: page.compact ? 10 : 14
                anchors.bottomMargin: 8
                height: 34
                width: Math.min(parent.width - (page.compact ? 20 : 28), 620)
                radius: 11
                color: Theme.colors.glass
                border.width: 1
                border.color: Theme.colors.border
                opacity: 0.96
                z: 23
                clip: true

                Row {
                    id: hintRow
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Icon {
                        name: page.hintIcon
                        size: 15
                        color: Editor.tool === "wire" && Editor.wireStartKey.length > 0 ? Theme.colors.accent : Theme.colors.textSecondary
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        text: page.hintText
                        color: Editor.tool === "wire" && Editor.wireStartKey.length > 0 ? Theme.colors.text : Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, hintBar.width - 54)
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            // ----------------------------------------------------------------
            // Status bar (bottom of stage)
            // ----------------------------------------------------------------
            Rectangle {
                id: statusBar
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: page.compact ? 38 : 42
                color: Qt.rgba(Theme.colors.bg.r, Theme.colors.bg.g, Theme.colors.bg.b, 0.86)
                z: 22

                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: Qt.rgba(Theme.colors.border.r, Theme.colors.border.g, Theme.colors.border.b, 0.7)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: page.compact ? 10 : 14
                    anchors.rightMargin: page.compact ? 10 : 14
                    spacing: page.compact ? 7 : 12

                    Rectangle {
                        width: 7
                        height: 7
                        radius: 4
                        color: Sim.state === "running" ? Theme.colors.success
                              : Sim.state === "paused" ? Theme.colors.warning
                              : Sim.state === "fault" ? Theme.colors.danger : Theme.colors.textMuted
                    }
                    Text {
                        visible: !page.compact
                        text: page.board.nameKey ? qsTr(page.board.nameKey) : Editor.boardId
                        color: Theme.colors.text
                        font.family: Theme.fontText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.maximumWidth: 190
                    }
                    Rectangle { visible: !page.compact; width: 1; height: 14; color: Theme.colors.border }
                    Text {
                        text: qsTr("status.simTime").arg((Sim.simTimeMs / 1000).toFixed(2))
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    Text {
                        visible: !page.compact
                        text: qsTr("status.cycles").arg(page.formatCount(Sim.cycles))
                        color: Theme.colors.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    Text {
                        visible: !page.compact
                        text: qsTr("status.rtf").arg(Sim.realtimeFactor > 0 ? Sim.realtimeFactor.toFixed(2) : "0.00")
                        color: Theme.colors.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    Badge {
                        visible: Sim.shortCircuit
                        text: qsTr("status.short")
                        tone: "danger"
                        iconName: "warning"
                        height: 21
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        visible: !page.compact
                        height: 24
                        width: snapRow.implicitWidth + 16
                        radius: 8
                        color: snapHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt
                        border.width: 1
                        border.color: Theme.colors.border

                        Row {
                            id: snapRow
                            anchors.centerIn: parent
                            spacing: 5
                            Icon { name: App.snapToGrid ? "grid_on" : "grid_off"; size: 13; color: App.snapToGrid ? Theme.colors.accent : Theme.colors.textMuted; anchors.verticalCenter: parent.verticalCenter }
                            Text {
                                text: qsTr("status.snap") + ": " + (App.snapToGrid ? qsTr("status.snapOn") : qsTr("status.snapOff"))
                                color: Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                        HoverHandler { id: snapHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: App.snapToGrid = !App.snapToGrid }
                    }
                    Text {
                        visible: page.expanded
                        text: "F5 · Ctrl+R"
                        color: Theme.colors.textMuted
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                    }
                }
            }
        }

        InspectorPanel {
            visible: page.expanded
            Layout.preferredWidth: 320
            Layout.fillHeight: true
            onNavigateRequested: function(target) { page.navigateRequested(target) }
        }
    }

    // ======================================================================
    // Slide-over drawers for medium & compact layouts
    // ======================================================================
    Rectangle {
        id: partsScrim
        anchors.fill: parent
        color: Theme.colors.scrim
        visible: page.partsDrawerOpen
        opacity: page.partsDrawerOpen ? 1 : 0
        z: 50

        MouseArea {
            anchors.fill: parent
            onClicked: page.partsDrawerOpen = false
        }
    }

    Item {
        id: partsLayer
        anchors.fill: parent
        z: 60
        visible: page.partsDrawerOpen

        Rectangle {
            id: partsSheet
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.leftMargin: 10
            anchors.topMargin: 10
            anchors.bottomMargin: 10
            width: Math.min(330, page.width - 34)
            x: page.partsDrawerOpen ? 0 : -width - 20
            Behavior on x {
                enabled: !App.reduceMotion
                NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
            }

            PartsLibraryPanel {
                anchors.fill: parent
                overlay: true
                onPartAdded: function(partId) { page.addPart(partId) }
                onCloseRequested: page.partsDrawerOpen = false
            }
        }
    }

    Rectangle {
        id: inspectorScrim
        anchors.fill: parent
        color: Theme.colors.scrim
        visible: page.inspectorDrawerOpen
        opacity: page.inspectorDrawerOpen ? 1 : 0
        z: 50

        MouseArea {
            anchors.fill: parent
            onClicked: page.inspectorDrawerOpen = false
        }
    }

    Item {
        id: inspectorLayer
        anchors.fill: parent
        z: 60
        visible: page.inspectorDrawerOpen

        InspectorPanel {
            visible: page.medium
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.rightMargin: 10
            anchors.topMargin: 10
            anchors.bottomMargin: 10
            width: Math.min(360, page.width - 34)
            overlay: true
            onCloseRequested: page.inspectorDrawerOpen = false
            onNavigateRequested: function(target) {
                page.inspectorDrawerOpen = false
                page.navigateRequested(target)
            }
        }

        InspectorPanel {
            visible: page.compact
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 0
            anchors.rightMargin: 0
            anchors.bottomMargin: 0
            height: Math.min(page.height * 0.78, 640)
            radius: 22
            overlay: true
            onCloseRequested: page.inspectorDrawerOpen = false
            onNavigateRequested: function(target) {
                page.inspectorDrawerOpen = false
                page.navigateRequested(target)
            }
        }
    }

    // ======================================================================
    // Overflow actions popup
    // ======================================================================
    Popup {
        id: moreToolsPopup
        parent: page
        x: Math.max(10, Math.min(page.width - width - 10, moreToolsButton.mapToItem(page, 0, 0).x))
        y: moreToolsButton.mapToItem(page, 0, moreToolsButton.height).y + 8
        width: 230
        padding: 0
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.colors.surfaceElevated
            radius: Theme.radiusLarge
            border.width: 1
            border.color: Theme.colors.borderStrong
        }

        contentItem: ColumnLayout {
            spacing: 0
            Item { implicitHeight: 8 }
            Repeater {
                model: [
                    { icon: "iron", label: qsTr("workbench.solderAll"), action: "solderAll", enabled: true },
                    { icon: "center_focus_strong", label: qsTr("workbench.view.focus"), action: "focus", enabled: Editor.selectedKind !== "" },
                    { icon: App.showGrid ? "grid_off" : "grid_on", label: qsTr("settings.showGrid"), action: "grid", enabled: true },
                    { icon: "rotate_right", label: qsTr("workbench.tools.rotate"), action: "rotate", enabled: Editor.selectedKind === "component" },
                    { icon: "content_copy", label: qsTr("workbench.tools.duplicate"), action: "duplicate", enabled: Editor.selectedKind === "component" && !Editor.selection.isBoard },
                    { icon: "delete", label: qsTr("workbench.tools.delete"), action: "delete", enabled: Editor.selectedKind !== "" && !(Editor.selectedKind === "component" && Editor.selection.isBoard), danger: true }
                ]
                delegate: Rectangle {
                    id: moreRow
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    Layout.preferredHeight: 38
                    radius: 9
                    color: moreHover.hovered && modelData.enabled ? Theme.colors.surfaceHover : "transparent"
                    opacity: modelData.enabled ? 1.0 : 0.4

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Icon {
                            name: moreRow.modelData.icon
                            size: 17
                            color: moreRow.modelData.danger ? Theme.colors.danger : Theme.colors.textSecondary
                        }
                        Text {
                            Layout.fillWidth: true
                            text: moreRow.modelData.label
                            color: moreRow.modelData.danger ? Theme.colors.danger : Theme.colors.text
                            font.family: Theme.fontText
                            font.pixelSize: 13
                        }
                    }
                    HoverHandler { id: moreHover; cursorShape: moreRow.modelData.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler {
                        enabled: moreRow.modelData.enabled
                        onTapped: {
                            moreToolsPopup.close()
                            var a = moreRow.modelData.action
                            if (a === "solderAll") Editor.solderAll()
                            else if (a === "focus") page.focusSelection()
                            else if (a === "grid") App.showGrid = !App.showGrid
                            else if (a === "rotate") Editor.rotateSelected(90)
                            else if (a === "duplicate") Editor.duplicateSelected()
                            else if (a === "delete") Editor.removeSelected()
                        }
                    }
                }
            }
            Item { implicitHeight: 8 }
        }
    }
}
