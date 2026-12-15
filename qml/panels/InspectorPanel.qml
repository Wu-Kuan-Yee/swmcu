import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Rectangle {
    id: panel

    property bool overlay: false
    signal closeRequested()
    signal navigateRequested(string page)

    readonly property var sel: Editor.selection
    readonly property bool hasSel: Editor.selectedKind !== ""
    readonly property bool isComponent: sel.type === "component"
    readonly property bool isBoard: isComponent && sel.isBoard === true
    readonly property bool isWire: sel.type === "wire"
    readonly property string compId: isComponent ? String(sel.id || "") : ""
    readonly property var definition: sel.definition || ({})
    readonly property var devState: isComponent ? (Sim.deviceStates[compId] || ({})) : ({})
    readonly property string compName: definition.nameKey ? qsTr(definition.nameKey) : (isBoard ? qsTr("inspector.board") : qsTr("inspector.component"))
    readonly property string compDesc: definition.descKey ? qsTr(definition.descKey) : ""
    readonly property var stateRows: buildStateRows()
    readonly property var propDefs: definition.properties || []

    color: Theme.colors.surface
    radius: Theme.radiusLarge
    border.width: 1
    border.color: Theme.colors.border
    clip: true

    function colorFor(name) {
        switch (name) {
        case "red": return "#ef4444"
        case "green": return "#22c55e"
        case "blue": return "#3b82f6"
        case "amber": return "#f59e0b"
        case "white": return "#f8fafc"
        case "cyan": return "#22d3ee"
        default: return Theme.colors.accent
        }
    }

    function optionText(key, option) {
        if (key === "color")
            return qsTr("inspector.color." + option)
        if (key === "resistance")
            return option + " Ω"
        return String(option)
    }

    function buildStateRows() {
        var s = devState || {}
        var kind = sel.kind || ""
        var rows = []
        if (kind === "led") {
            rows.push({ label: qsTr("inspector.state"),
                        value: s.on ? qsTr("inspector.stateOn") : qsTr("inspector.stateOff"),
                        tone: s.on ? "success" : "neutral",
                        swatch: colorFor(s.color || "red") })
        } else if (kind === "rgb_led") {
            rows.push({ label: qsTr("inspector.state"),
                        value: s.on ? qsTr("inspector.stateOn") : qsTr("inspector.stateOff"),
                        tone: s.on ? "success" : "neutral",
                        swatches: [{ color: "#ef4444", on: s.r === true },
                                   { color: "#22c55e", on: s.g === true },
                                   { color: "#3b82f6", on: s.b === true }] })
        } else if (kind === "button") {
            rows.push({ label: qsTr("inspector.state"),
                        value: s.pressed ? qsTr("inspector.buttonPressed") : qsTr("inspector.buttonReleased"),
                        tone: s.pressed ? "accent" : "neutral" })
        } else if (kind === "buzzer") {
            rows.push({ label: qsTr("inspector.state"),
                        value: s.on ? qsTr("inspector.stateOn") : qsTr("inspector.stateOff"),
                        tone: s.on ? "warning" : "neutral" })
        } else if (kind === "dc_motor") {
            rows.push({ label: qsTr("inspector.state"),
                        value: s.on ? qsTr("inspector.stateOn") : qsTr("inspector.stateOff"),
                        tone: s.on ? "success" : "neutral" })
        } else if (kind === "servo") {
            rows.push({ label: qsTr("inspector.value"),
                        value: Math.round(s.angle !== undefined ? s.angle : 90) + "°",
                        tone: "info" })
        } else if (kind === "potentiometer" || kind === "ldr" || kind === "temp_sensor") {
            if (kind === "temp_sensor") {
                rows.push({ label: qsTr("inspector.temperature"),
                            value: (s.temperature !== undefined ? s.temperature : 25).toFixed(0) + " °C",
                            tone: "warning" })
            } else {
                rows.push({ label: qsTr("inspector.value"),
                            value: Math.round((s.value !== undefined ? s.value : 0) * 100) + "%",
                            tone: "info",
                            bar: s.value !== undefined ? s.value : 0 })
            }
            rows.push({ label: qsTr("inspector.voltage"),
                        value: (s.voltage !== undefined ? s.voltage : 0).toFixed(2) + " V",
                        tone: "info" })
        } else if (kind === "seven_segment") {
            rows.push({ label: qsTr("inspector.segments"),
                        value: (s.on ? qsTr("inspector.stateOn") : qsTr("inspector.stateOff")) + " · 0x" + Number(s.segments || 0).toString(16).toUpperCase(),
                        tone: s.on ? "success" : "neutral" })
        } else if (kind === "resistor") {
            rows.push({ label: qsTr("inspector.prop.resistance"),
                        value: String(s.resistance !== undefined ? s.resistance : "330") + " Ω",
                        tone: "neutral" })
        }
        return rows
    }

    function pinLevelText(pin) {
        if (pin.analog)
            return qsTr("inspector.pinAnalog") + " " + pin.voltage.toFixed(2) + " V"
        if (pin.level === 1)
            return qsTr("inspector.pinLevelHigh")
        return qsTr("inspector.pinLevelLow")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 10
            Layout.topMargin: 14
            Layout.bottomMargin: 8
            spacing: 8
            Icon { name: "tune"; size: 18; color: Theme.colors.accent }
            Text {
                Layout.fillWidth: true
                text: qsTr("workbench.inspector")
                color: Theme.colors.text
                font.family: Theme.fontDisplay
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
            IconButton {
                visible: panel.overlay
                dense: true
                iconName: "close"
                tooltip: qsTr("common.close")
                onClicked: panel.closeRequested()
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12

                Item { implicitHeight: 4 }

                // =======================================================
                // Empty state
                // =======================================================
                ColumnLayout {
                    visible: !panel.hasSel
                    Layout.fillWidth: true
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    spacing: 12

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: emptyCol.implicitHeight + 32
                        radius: Theme.radiusLarge
                        color: Theme.colors.surfaceAlt
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            id: emptyCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 6
                            Icon {
                                Layout.alignment: Qt.AlignHCenter
                                name: "near_me"
                                size: 26
                                color: Theme.colors.textMuted
                            }
                            Text {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("workbench.selectionEmptyTitle")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("workbench.selectionEmptyBody")
                                color: Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                lineHeight: 1.3
                            }
                        }
                    }

                    BoardSummary {
                        Layout.fillWidth: true
                        onFirmwareRequested: panel.navigateRequested("firmware")
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: tipsCol.implicitHeight + 26
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            id: tipsCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 8
                            RowLayout {
                                spacing: 7
                                Icon { name: "tips_and_updates"; size: 16; color: Theme.colors.warning }
                                Text {
                                    text: qsTr("workbench.tips")
                                    color: Theme.colors.text
                                    font.family: Theme.fontText
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }
                            Repeater {
                                model: [
                                    { icon: "open_with", text: qsTr("workbench.tipMove") },
                                    { icon: "360", text: qsTr("workbench.tipOrbit") },
                                    { icon: "touch_app", text: qsTr("workbench.tipPress") },
                                    { icon: "cable", text: qsTr("workbench.tipWire") }
                                ]
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Icon {
                                        name: tipRow.modelData.icon
                                        size: 14
                                        color: Theme.colors.textMuted
                                        Layout.alignment: Qt.AlignTop
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: tipRow.modelData.text
                                        color: Theme.colors.textSecondary
                                        font.family: Theme.fontText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        lineHeight: 1.3
                                    }
                                    id: tipRow
                                }
                            }
                        }
                    }

                    BoardPinMonitor {
                        Layout.fillWidth: true
                    }
                }

                // =======================================================
                // Selected MCU board
                // =======================================================
                ColumnLayout {
                    visible: panel.isBoard
                    Layout.fillWidth: true
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    spacing: 12

                    BoardSummary {
                        Layout.fillWidth: true
                        onFirmwareRequested: panel.navigateRequested("firmware")
                    }

                    BoardPinMonitor {
                        Layout.fillWidth: true
                    }
                }

                // =======================================================
                // Selected part
                // =======================================================
                ColumnLayout {
                    visible: panel.isComponent && !panel.isBoard
                    Layout.fillWidth: true
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    spacing: 12

                    // Identity card
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: identityRow.implicitHeight + 28
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        RowLayout {
                            id: identityRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 12

                            Rectangle {
                                width: 68
                                height: 56
                                radius: 13
                                color: Theme.colors.surfaceAlt
                                border.width: 1
                                border.color: Theme.colors.border
                                PartGlyph {
                                    anchors.centerIn: parent
                                    width: 58
                                    height: 44
                                    glyph: panel.definition.glyph || "led"
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        Layout.fillWidth: true
                                        text: panel.compName
                                        color: Theme.colors.text
                                        font.family: Theme.fontDisplay
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Badge {
                                        text: qsTr("library.pinCount").arg(panel.definition.pins ? panel.definition.pins.length : 0)
                                        tone: "neutral"
                                        height: 21
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: panel.compDesc
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    lineHeight: 1.3
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 3
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    // Actions
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        AppButton {
                            dense: true
                            iconName: "rotate_right"
                            text: qsTr("workbench.tools.rotate")
                            variant: "secondary"
                            tooltip: qsTr("tooltip.rotate")
                            onClicked: Editor.rotateSelected(90)
                        }
                        IconButton {
                            dense: true
                            variant: "secondary"
                            iconName: "content_copy"
                            tooltip: qsTr("tooltip.duplicate")
                            onClicked: Editor.duplicateSelected()
                        }
                        Item { Layout.fillWidth: true }
                        AppButton {
                            dense: true
                            iconName: "delete"
                            text: qsTr("workbench.tools.delete")
                            variant: "danger"
                            tooltip: qsTr("tooltip.delete")
                            onClicked: Editor.removeSelected()
                        }
                    }

                    // Live state
                    Rectangle {
                        visible: panel.stateRows.length > 0 || panel.sel.kind === "button"
                        Layout.fillWidth: true
                        implicitHeight: stateCol.implicitHeight + 28
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            id: stateCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7
                                Icon { name: "monitoring"; size: 16; color: Theme.colors.accent }
                                Text {
                                    text: qsTr("inspector.state")
                                    color: Theme.colors.text
                                    font.family: Theme.fontText
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            Repeater {
                                model: panel.stateRows
                                delegate: ColumnLayout {
                                    id: stateRow
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 5

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 7
                                        Text {
                                            Layout.fillWidth: true
                                            text: stateRow.modelData.label
                                            color: Theme.colors.textSecondary
                                            font.family: Theme.fontText
                                            font.pixelSize: 12
                                        }
                                        Row {
                                            visible: stateRow.modelData.swatches !== undefined
                                            spacing: 4
                                            Repeater {
                                                model: stateRow.modelData.swatches || []
                                                delegate: Rectangle {
                                                    required property var modelData
                                                    width: 11
                                                    height: 11
                                                    radius: 6
                                                    color: modelData.color
                                                    opacity: modelData.on ? 1.0 : 0.22
                                                    border.width: 1
                                                    border.color: Qt.rgba(255, 255, 255, 0.25)
                                                }
                                            }
                                        }
                                        Rectangle {
                                            visible: stateRow.modelData.swatch !== undefined
                                            width: 11
                                            height: 11
                                            radius: 6
                                            color: stateRow.modelData.swatch || Theme.colors.accent
                                        }
                                        Badge {
                                            text: stateRow.modelData.value
                                            tone: stateRow.modelData.tone || "neutral"
                                            height: 22
                                        }
                                    }

                                    Rectangle {
                                        visible: stateRow.modelData.bar !== undefined
                                        Layout.fillWidth: true
                                        height: 5
                                        radius: 3
                                        color: Theme.colors.surfaceAlt
                                        Rectangle {
                                            width: parent.width * Math.max(0, Math.min(1, stateRow.modelData.bar || 0))
                                            height: parent.height
                                            radius: 3
                                            color: Theme.colors.accent
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: panel.sel.kind === "button"
                                Layout.fillWidth: true
                                spacing: 6
                                AppButton {
                                    Layout.fillWidth: true
                                    iconName: "touch_app"
                                    text: pressed ? qsTr("inspector.buttonPressed") : qsTr("inspector.buttonPress")
                                    variant: pressed ? "primary" : "soft"
                                    tooltip: qsTr("inspector.buttonHint")
                                    onPressedChanged: Editor.setButtonPressed(panel.compId, pressed)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("inspector.buttonHint")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }

                    // Editable properties
                    Rectangle {
                        visible: panel.propDefs.length > 0
                        Layout.fillWidth: true
                        implicitHeight: propsCol.implicitHeight + 28
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            id: propsCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7
                                Icon { name: "tune"; size: 16; color: Theme.colors.accent }
                                Text {
                                    text: qsTr("inspector.properties")
                                    color: Theme.colors.text
                                    font.family: Theme.fontText
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            Repeater {
                                model: panel.propDefs
                                delegate: ColumnLayout {
                                    id: propBlock
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 6

                                    PropertySliderRow {
                                        visible: propBlock.modelData.type === "range"
                                        Layout.fillWidth: true
                                        label: qsTr(propBlock.modelData.labelKey)
                                        from: propBlock.modelData.min
                                        to: propBlock.modelData.max
                                        stepSize: propBlock.modelData.step
                                        unit: propBlock.modelData.unit || ""
                                        percent: propBlock.modelData.key === "value" && propBlock.modelData.max <= 1.0001
                                        decimals: propBlock.modelData.key === "temperature" ? 0 : 2
                                        propertyValue: {
                                            var v = panel.sel.props ? panel.sel.props[propBlock.modelData.key] : undefined
                                            return v !== undefined ? Number(v) : Number(propBlock.modelData.default)
                                        }
                                        onEdited: function(value) {
                                            Editor.setComponentProperty(panel.compId, propBlock.modelData.key, value, true)
                                        }
                                        onEditStarted: Editor.beginLiveEdit()
                                        onEditFinished: Editor.endLiveEdit()
                                    }

                                    ColumnLayout {
                                        visible: propBlock.modelData.type === "enum"
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Text {
                                            text: qsTr(propBlock.modelData.labelKey)
                                            color: Theme.colors.textSecondary
                                            font.family: Theme.fontText
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                        Flow {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Repeater {
                                                model: propBlock.modelData.options || []
                                                delegate: Rectangle {
                                                    id: optChip
                                                    required property var modelData
                                                    readonly property bool selected: {
                                                        var cur = panel.sel.props ? panel.sel.props[propBlock.modelData.key] : undefined
                                                        if (cur === undefined)
                                                            cur = propBlock.modelData.default
                                                        return String(cur) === String(optChip.modelData)
                                                    }
                                                    implicitHeight: 30
                                                    implicitWidth: optRow.implicitWidth + 18
                                                    radius: 9
                                                    color: selected ? Theme.colors.accentSoft
                                                                    : (optHover.hovered ? Theme.colors.surfaceHover : Theme.colors.surfaceAlt)
                                                    border.width: 1
                                                    border.color: selected ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.5)
                                                                           : Theme.colors.border
                                                    RowLayout {
                                                        id: optRow
                                                        anchors.centerIn: parent
                                                        spacing: 5
                                                        Rectangle {
                                                            visible: propBlock.modelData.key === "color"
                                                            width: 10
                                                            height: 10
                                                            radius: 5
                                                            color: panel.colorFor(optChip.modelData)
                                                        }
                                                        Text {
                                                            text: panel.optionText(propBlock.modelData.key, optChip.modelData)
                                                            color: optChip.selected ? Theme.colors.accent : Theme.colors.textSecondary
                                                            font.family: Theme.fontText
                                                            font.pixelSize: 12
                                                            font.weight: optChip.selected ? Font.DemiBold : Font.Medium
                                                        }
                                                    }
                                                    HoverHandler { id: optHover; cursorShape: Qt.PointingHandCursor }
                                                    TapHandler {
                                                        onTapped: Editor.setComponentProperty(panel.compId, propBlock.modelData.key, optChip.modelData)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Geometry
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 66
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10
                            Repeater {
                                model: [
                                    { label: "X", value: Number(panel.sel.x || 0).toFixed(2) + " cm" },
                                    { label: "Z", value: Number(panel.sel.z || 0).toFixed(2) + " cm" },
                                    { label: qsTr("inspector.rotation"), value: Math.round(Number(panel.sel.rotation || 0)) + "°" }
                                ]
                                delegate: ColumnLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        text: posRow.modelData.label
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontText
                                        font.pixelSize: 10
                                    }
                                    Text {
                                        text: posRow.modelData.value
                                        color: Theme.colors.text
                                        font.family: Theme.fontMono
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    id: posRow
                                }
                            }
                        }
                    }
                }

                // =======================================================
                // Selected wire
                // =======================================================
                ColumnLayout {
                    visible: panel.isWire
                    Layout.fillWidth: true
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    spacing: 12

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: wireCol.implicitHeight + 28
                        radius: Theme.radiusLarge
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            id: wireCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 9
                                Rectangle {
                                    width: 38
                                    height: 38
                                    radius: 11
                                    color: Theme.colors.accentSoft
                                    Icon { anchors.centerIn: parent; name: "cable"; size: 20; color: Theme.colors.accent }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        text: qsTr("inspector.wire")
                                        color: Theme.colors.text
                                        font.family: Theme.fontDisplay
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                    }
                                    Text {
                                        text: panel.sel.soldered ? qsTr("inspector.soldered") : qsTr("inspector.unsoldered")
                                        color: panel.sel.soldered ? Theme.colors.success : Theme.colors.textMuted
                                        font.family: Theme.fontText
                                        font.pixelSize: 12
                                    }
                                }
                                Rectangle {
                                    width: 18
                                    height: 18
                                    radius: 9
                                    color: panel.sel.color || Theme.colors.accent
                                    border.width: 1
                                    border.color: Qt.rgba(255, 255, 255, 0.35)
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.colors.border }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    text: qsTr("inspector.from")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                    Layout.preferredWidth: 38
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        text: panel.sel.fromNameKey ? qsTr(panel.sel.fromNameKey) : String(panel.sel.fromComponent || "")
                                        color: Theme.colors.text
                                        font.family: Theme.fontText
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: String(panel.sel.fromComponent || "") + " · " + String(panel.sel.fromPin || "")
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                    }
                                }
                                Badge {
                                    text: String(panel.sel.fromPinLabel || panel.sel.fromPin || "")
                                    tone: "neutral"
                                    mono: true
                                    height: 22
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    text: qsTr("inspector.to")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                    Layout.preferredWidth: 38
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        text: panel.sel.toNameKey ? qsTr(panel.sel.toNameKey) : String(panel.sel.toComponent || "")
                                        color: Theme.colors.text
                                        font.family: Theme.fontText
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: String(panel.sel.toComponent || "") + " · " + String(panel.sel.toPin || "")
                                        color: Theme.colors.textMuted
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                    }
                                }
                                Badge {
                                    text: String(panel.sel.toPinLabel || panel.sel.toPin || "")
                                    tone: "neutral"
                                    mono: true
                                    height: 22
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        AppButton {
                            Layout.fillWidth: true
                            iconName: "iron"
                            text: panel.sel.soldered ? qsTr("inspector.desolderAction") : qsTr("inspector.solderAction")
                            variant: panel.sel.soldered ? "secondary" : "primary"
                            onClicked: Editor.toggleSolder(panel.sel.id)
                        }
                        AppButton {
                            iconName: "delete"
                            text: qsTr("workbench.tools.delete")
                            variant: "danger"
                            onClicked: Editor.removeSelected()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 44
                        radius: 12
                        color: Theme.colors.surfaceAlt
                        border.width: 1
                        border.color: Theme.colors.border
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8
                            Icon { name: "tips_and_updates"; size: 15; color: Theme.colors.warning }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("workbench.tool.solderHint")
                                color: Theme.colors.textSecondary
                                font.family: Theme.fontText
                                font.pixelSize: 11
                                wrapMode: Text.Wrap
                                lineHeight: 1.25
                            }
                        }
                    }
                }

                Item { implicitHeight: 10 }
            }
        }
    }
}
