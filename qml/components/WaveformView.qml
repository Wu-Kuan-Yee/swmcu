import QtQuick

// Logic / analog trace plot fed by Sim.traces. Draws all probed signals on a
// shared time axis with automatic digital/analog scaling.
Item {
    id: root

    property var traces: Sim.traces
    property bool compact: false

    readonly property int rowHeight: compact ? 40 : 48
    readonly property int headerHeight: 8
    implicitHeight: Math.max(140, headerHeight + traces.length * rowHeight + 16)
    height: implicitHeight

    onTracesChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    Connections {
        target: Sim
        function onTelemetryChanged() {
            if (root.visible)
                canvas.requestPaint()
        }
    }
    Connections {
        target: Theme
        function onChanged() { canvas.requestPaint() }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        renderStrategy: Canvas.Cooperative

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = canvas.width
            var h = canvas.height
            if (w <= 0 || h <= 0)
                return
            var traces = root.traces || []
            if (traces.length === 0)
                return

            var C = Theme.colors
            var palette = [C.accent, C.success, C.warning, C.info, "#a78bfa", "#ec4899", "#f97316", "#14b8a6"]
            var labelW = root.compact ? 86 : Math.min(150, Math.max(110, w * 0.22))
            var valueW = root.compact ? 42 : 62
            var plotX = labelW
            var plotW = Math.max(40, w - labelW - valueW - 8)
            var rowH = root.rowHeight
            var topPad = root.headerHeight

            function withAlpha(col, a) {
                if (typeof col === "string") {
                    var c = Qt.darker(col, 1.0)
                    return Qt.rgba(c.r, c.g, c.b, a)
                }
                return Qt.rgba(col.r, col.g, col.b, a)
            }

            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            for (var i = 0; i < traces.length; ++i) {
                var t = traces[i]
                var values = t.values || []
                var col = palette[i % palette.length]
                var rowTop = topPad + i * rowH
                var rowBottom = rowTop + rowH - 8
                var isDigital = t.kind !== "analog"

                // Row separator.
                if (i > 0) {
                    ctx.strokeStyle = "rgba(148,163,184,0.14)"
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.moveTo(0, rowTop)
                    ctx.lineTo(w, rowTop)
                    ctx.stroke()
                }

                // Labels.
                var part = Library.part(t.partId || "")
                var compName = part && part.nameKey ? qsTr(part.nameKey) : ""
                ctx.textBaseline = "middle"
                ctx.textAlign = "left"
                ctx.fillStyle = C.text
                ctx.font = "600 " + (root.compact ? "11px" : "12px") + " '" + Theme.fontMono + "'"
                ctx.fillText(String(t.pin || "?"), 4, rowTop + rowH * 0.34)
                ctx.fillStyle = C.textSecondary
                ctx.font = "500 " + (root.compact ? "9px" : "10px") + " '" + Theme.fontText + "'"
                var nameMax = labelW - 12
                var shown = compName
                while (shown.length > 1 && ctx.measureText(shown).width > nameMax)
                    shown = shown.slice(0, -2)
                if (shown.length < compName.length)
                    shown += "…"
                ctx.fillText(shown, 4, rowTop + rowH * 0.64)

                // Plot frame.
                var yHigh = rowTop + 8
                var yLow = rowBottom
                var yMid = (yHigh + yLow) / 2

                ctx.strokeStyle = "rgba(148,163,184,0.14)"
                ctx.lineWidth = 1
                ctx.setLineDash(isDigital ? [] : [3, 4])
                ctx.beginPath()
                ctx.moveTo(plotX, isDigital ? yHigh : yMid)
                ctx.lineTo(plotX + plotW, isDigital ? yHigh : yMid)
                if (isDigital) {
                    ctx.moveTo(plotX, yLow)
                    ctx.lineTo(plotX + plotW, yLow)
                }
                ctx.stroke()
                ctx.setLineDash([])

                // Vertical time grid.
                ctx.strokeStyle = "rgba(148,163,184,0.08)"
                for (var g = 1; g < 5; ++g) {
                    var gx = plotX + plotW * g / 5
                    ctx.beginPath()
                    ctx.moveTo(gx, rowTop + 5)
                    ctx.lineTo(gx, rowBottom + 2)
                    ctx.stroke()
                }

                if (values.length < 2)
                    continue

                function mapX(idx) {
                    return plotX + (idx / (values.length - 1)) * plotW
                }
                function mapY(v) {
                    if (isDigital)
                        return v > 0.5 ? yHigh : yLow
                    var n = Math.max(0, Math.min(1, v / 3.3))
                    return yLow - n * (yLow - yHigh)
                }

                if (isDigital) {
                    // Step waveform.
                    ctx.strokeStyle = col
                    ctx.lineWidth = root.compact ? 1.8 : 2.2
                    ctx.beginPath()
                    var prevY = mapY(values[0])
                    ctx.moveTo(mapX(0), prevY)
                    for (var s = 1; s < values.length; ++s) {
                        var y = mapY(values[s])
                        if (y !== prevY) {
                            var x = mapX(s)
                            ctx.lineTo(x, prevY)
                            ctx.lineTo(x, y)
                            prevY = y
                        }
                    }
                    ctx.lineTo(mapX(values.length - 1), prevY)
                    ctx.stroke()

                    // Subtle high-level fill.
                    ctx.fillStyle = withAlpha(col, 0.08)
                    ctx.beginPath()
                    ctx.moveTo(mapX(0), yLow)
                    for (var f = 0; f < values.length; ++f) {
                        var fy = mapY(values[f])
                        ctx.lineTo(mapX(f), fy)
                    }
                    ctx.lineTo(mapX(values.length - 1), yLow)
                    ctx.closePath()
                    ctx.fill()
                } else {
                    // Analog curve with soft fill.
                    var grad = ctx.createLinearGradient(0, yHigh, 0, yLow)
                    grad.addColorStop(0, withAlpha(col, 0.22))
                    grad.addColorStop(1, withAlpha(col, 0.01))
                    ctx.fillStyle = grad
                    ctx.beginPath()
                    ctx.moveTo(mapX(0), yLow)
                    for (var a = 0; a < values.length; ++a)
                        ctx.lineTo(mapX(a), mapY(values[a]))
                    ctx.lineTo(mapX(values.length - 1), yLow)
                    ctx.closePath()
                    ctx.fill()

                    ctx.strokeStyle = col
                    ctx.lineWidth = root.compact ? 1.8 : 2.3
                    ctx.beginPath()
                    for (var p = 0; p < values.length; ++p) {
                        var px = mapX(p)
                        var py = mapY(values[p])
                        if (p === 0)
                            ctx.moveTo(px, py)
                        else
                            ctx.lineTo(px, py)
                    }
                    ctx.stroke()
                }

                // End marker.
                var lastV = values[values.length - 1]
                var endX = mapX(values.length - 1)
                var endY = mapY(lastV)
                ctx.fillStyle = col
                ctx.beginPath()
                ctx.arc(endX, endY, root.compact ? 2.6 : 3.2, 0, Math.PI * 2)
                ctx.fill()

                // Current value readout.
                ctx.textAlign = "right"
                ctx.fillStyle = C.text
                ctx.font = "600 " + (root.compact ? "10px" : "11px") + " '" + Theme.fontMono + "'"
                var valueText = isDigital ? (lastV > 0.5 ? "1" : "0") : lastV.toFixed(2) + " V"
                ctx.fillText(valueText, w - 4, rowTop + rowH * 0.5)
            }
        }
    }
}
