import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    signal navigateRequested(string page)

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180
    property string pinFilter: ""
    property var regs: buildRegisters()

    function formatCount(n) {
        var s = String(Math.round(n || 0))
        var out = ""
        while (s.length > 3) {
            out = "," + s.slice(-3) + out
            s = s.slice(0, -3)
        }
        return s + out
    }

    function formatHex(v) {
        var n = Number(v || 0)
        var s = n.toString(16).toUpperCase()
        while (s.length < 8)
            s = "0" + s
        return "0x" + s
    }

    function buildRegisters() {
        var st = Sim.cpuState || {}
        var keys = Object.keys(st)
        if (keys.length === 0)
            return []
        var out = []
        var order = []
        if (st.x0 !== undefined) {
            order.push("pc")
            for (var x = 0; x < 32; ++x)
                order.push("x" + x)
        } else if (st.r0 !== undefined) {
            order.push("pc", "sp", "lr", "xpsr")
            for (var r = 0; r < 13; ++r)
                order.push("r" + r)
        } else {
            order.push("pc", "sp", "sreg")
            for (var a = 0; a < 32; ++a)
                order.push("r" + a)
        }
        for (var i = 0; i < order.length; ++i) {
            var k = order[i]
            if (st[k] === undefined)
                continue
            var v = st[k]
            var isCycle = k === "cycles"
            var isSreg = k === "sreg" || k === "xpsr"
            out.push({
                key: k.toUpperCase(),
                value: isCycle ? formatCount(v) : (typeof v === "number" ? (isSreg ? "0x" + Number(v).toString(16).toUpperCase() : formatHex(v)) : String(v)),
                highlight: k === "pc" || k === "sp"
            })
        }
        return out
    }

    readonly property var statCards: [
        { key: "state", label: qsTr("monitor.stats.state"), icon: "monitoring" },
        { key: "time", label: qsTr("monitor.stats.time"), icon: "timer" },
        { key: "cycles", label: qsTr("monitor.stats.cycles"), icon: "speed" },
        { key: "speed", label: qsTr("monitor.stats.realtime"), icon: "bolt" },
        { key: "flash", label: qsTr("monitor.stats.flash"), icon: "memory" },
        { key: "electrical", label: qsTr("monitor.stats.short"), icon: "bolt" }
    ]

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
            spacing: page.compact ? 12 : 16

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
                            Icon { anchors.centerIn: parent; name: "monitoring"; size: 20; color: Theme.colors.accent }
                        }
                        Text {
                            text: qsTr("monitor.title")
                            color: Theme.colors.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: page.compact ? 24 : 30
                            font.weight: Font.Bold
                            font.letterSpacing: -0.4
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("monitor.subtitle")
                        color: Theme.colors.textSecondary
                        font.family: Theme.fontText
                        font.pixelSize: page.compact ? 13 : 14
                        wrapMode: Text.Wrap
                        lineHeight: 1.35
                    }
                }

                Badge {
                    visible: !page.compact
                    text: qsTr("sim.state." + Sim.state)
                    tone: Sim.state === "running" ? "success" : Sim.state === "paused" ? "warning" : Sim.state === "fault" ? "danger" : "neutral"
                    dot: true
                    height: 28
                }
            }

            // Fault banner ---------------------------------------------------
            Rectangle {
                visible: Sim.state === "fault"
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                implicitHeight: faultRow.implicitHeight + 26
                radius: Theme.radiusLarge
                color: Theme.colors.dangerSoft
                border.width: 1
                border.color: Qt.rgba(Theme.colors.danger.r, Theme.colors.danger.g, Theme.colors.danger.b, 0.45)

                RowLayout {
                    id: faultRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 10
                    Icon { name: "error"; size: 20; color: Theme.colors.danger }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            text: qsTr("monitor.fault.title")
                            color: Theme.colors.danger
                            font.family: Theme.fontText
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: Sim.faultMessage.length > 0 ? Sim.faultMessage : qsTr("sim.faultHint")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                    }
                    AppButton {
                        dense: true
                        iconName: "restart_alt"
                        text: qsTr("monitor.fault.reset")
                        variant: "secondary"
                        onClicked: Sim.reset()
                    }
                }
            }

            // Telemetry cards ------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                columns: page.compact ? 2 : 3
                columnSpacing: 10
                rowSpacing: 10

                Repeater {
                    model: page.statCards
                    delegate: Rectangle {
                        id: statCard
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 86
                        radius: 14
                        color: Theme.colors.surface
                        border.width: 1
                        border.color: Theme.colors.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 13
                            anchors.rightMargin: 13
                            anchors.topMargin: 11
                            anchors.bottomMargin: 10
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Icon { name: statCard.modelData.icon; size: 14; color: Theme.colors.textMuted }
                                Text {
                                    Layout.fillWidth: true
                                    text: statCard.modelData.label
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: {
                                    switch (statCard.modelData.key) {
                                    case "state": return qsTr("sim.state." + Sim.state)
                                    case "time": return (Sim.simTimeMs / 1000).toFixed(2) + " s"
                                    case "cycles": return page.formatCount(Sim.cycles)
                                    case "speed": return Sim.speed > 0 ? (Sim.speed / 1e6).toFixed(1) + " MHz · " + Sim.realtimeFactor.toFixed(2) + "×" : "—"
                                    case "flash": return Sim.flashUsed + " / " + Sim.flashSize + " B"
                                    case "electrical": return Sim.shortCircuit ? qsTr("monitor.stats.shortCircuit") : qsTr("monitor.stats.ok")
                                    default: return "—"
                                    }
                                }
                                color: {
                                    if (statCard.modelData.key === "state")
                                        return Sim.state === "running" ? Theme.colors.success : Sim.state === "fault" ? Theme.colors.danger : Theme.colors.text
                                    if (statCard.modelData.key === "electrical" && Sim.shortCircuit)
                                        return Theme.colors.danger
                                    if (statCard.modelData.key === "speed" || statCard.modelData.key === "time" || statCard.modelData.key === "cycles")
                                        return Theme.colors.accent
                                    return Theme.colors.text
                                }
                                font.family: Theme.fontMono
                                font.pixelSize: page.compact ? 13 : 15
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: statCard.modelData.key === "flash"
                                Layout.fillWidth: true
                                height: 4
                                radius: 2
                                color: Theme.colors.surfaceAlt
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, Sim.flashSize > 0 ? Sim.flashUsed / Sim.flashSize : 0))
                                    height: parent.height
                                    radius: 2
                                    color: Theme.colors.accent
                                }
                            }
                            Rectangle {
                                visible: statCard.modelData.key === "speed"
                                Layout.fillWidth: true
                                height: 4
                                radius: 2
                                color: Theme.colors.surfaceAlt
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, Sim.clockHz > 0 ? Sim.speed / Sim.clockHz : 0))
                                    height: parent.height
                                    radius: 2
                                    color: Theme.colors.success
                                }
                            }
                        }
                    }
                }
            }

            // Serial + traces -------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                columns: page.compact ? 1 : 2
                columnSpacing: 14
                rowSpacing: 14

                SerialTerminal {
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.compact ? 320 : 360
                    compact: page.compact
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.compact ? 300 : 360
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Rectangle {
                                width: 28
                                height: 28
                                radius: 9
                                color: Theme.colors.accentSoft
                                Icon { anchors.centerIn: parent; name: "monitoring"; size: 16; color: Theme.colors.accent }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Text {
                                    text: qsTr("monitor.traces.title")
                                    color: Theme.colors.text
                                    font.family: Theme.fontText
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("monitor.traces.hint")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                            Badge {
                                visible: Sim.traces.length > 0
                                text: String(Sim.traces.length) + " ×"
                                tone: "accent"
                                mono: true
                                height: 21
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ScrollView {
                                anchors.fill: parent
                                visible: Sim.traces.length > 0
                                clip: true
                                contentWidth: availableWidth
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                ScrollBar.vertical.policy: ScrollBar.AsNeeded

                                WaveformView {
                                    width: parent.width
                                    traces: Sim.traces
                                }
                            }

                            Column {
                                anchors.centerIn: parent
                                visible: Sim.traces.length === 0
                                spacing: 8
                                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "monitoring"; size: 28; color: Theme.colors.textMuted }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: qsTr("monitor.traces.empty")
                                    color: Theme.colors.textSecondary
                                    font.family: Theme.fontText
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: Math.min(300, parent.parent.width - 40)
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("monitor.traces.emptyHint")
                                    color: Theme.colors.textMuted
                                    font.family: Theme.fontText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                    lineHeight: 1.3
                                }
                            }
                        }
                    }
                }
            }

            // Pins + registers -------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                Layout.leftMargin: page.compact ? 14 : 28
                Layout.rightMargin: page.compact ? 14 : 28
                Layout.bottomMargin: 28
                columns: (page.compact || page.medium) ? 1 : 2
                columnSpacing: 14
                rowSpacing: 14

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    implicitHeight: pinCol.implicitHeight + 28
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border

                    ColumnLayout {
                        id: pinCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 14
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7
                            Icon { name: "hub"; size: 16; color: Theme.colors.accent }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("monitor.pins.title")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            StyledTextField {
                                Layout.preferredWidth: page.compact ? 130 : 170
                                dense: true
                                leadingIcon: "search"
                                placeholderText: qsTr("monitor.pins.filter")
                                text: page.pinFilter
                                onTextChanged: page.pinFilter = text
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("monitor.pins.hint")
                            color: Theme.colors.textMuted
                            font.family: Theme.fontText
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                        BoardPinMonitor {
                            Layout.fillWidth: true
                            showHeader: false
                            filterText: page.pinFilter
                            color: "transparent"
                            border.width: 0
                            radius: 0
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: page.compact || page.medium
                    Layout.preferredWidth: page.compact || page.medium ? -1 : 380
                    Layout.maximumWidth: page.compact || page.medium ? 100000 : 380
                    implicitHeight: regsCol.implicitHeight + 28
                    radius: Theme.radiusLarge
                    color: Theme.colors.surface
                    border.width: 1
                    border.color: Theme.colors.border

                    ColumnLayout {
                        id: regsCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 14
                        spacing: 9

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7
                            Icon { name: "code"; size: 16; color: Theme.colors.accent }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("monitor.registers.title")
                                color: Theme.colors.text
                                font.family: Theme.fontText
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Badge {
                                visible: page.regs.length > 0
                                text: (Sim.state === "running" ? qsTr("sim.state.running") : Sim.state === "paused" ? qsTr("sim.state.paused") : qsTr("sim.state." + Sim.state))
                                tone: Sim.state === "running" ? "success" : "neutral"
                                dot: true
                                height: 21
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("monitor.registers.hint")
                            color: Theme.colors.textMuted
                            font.family: Theme.fontText
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                        Text {
                            visible: page.regs.length === 0
                            text: qsTr("monitor.registers.empty")
                            color: Theme.colors.textSecondary
                            font.family: Theme.fontText
                            font.pixelSize: 12
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 5
                            visible: page.regs.length > 0

                            Repeater {
                                model: page.regs
                                delegate: Rectangle {
                                    required property var modelData
                                    implicitHeight: 26
                                    implicitWidth: regRow.implicitWidth + 14
                                    radius: 7
                                    color: modelData.highlight ? Theme.colors.accentSoft : Theme.colors.surfaceAlt
                                    border.width: 1
                                    border.color: modelData.highlight ? Qt.rgba(Theme.colors.accent.r, Theme.colors.accent.g, Theme.colors.accent.b, 0.32)
                                                                      : Theme.colors.border

                                    RowLayout {
                                        id: regRow
                                        anchors.centerIn: parent
                                        spacing: 5
                                        Text {
                                            text: modelData.key
                                            color: modelData.highlight ? Theme.colors.accent : Theme.colors.textMuted
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                        Text {
                                            text: modelData.value
                                            color: Theme.colors.text
                                            font.family: Theme.fontMono
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
