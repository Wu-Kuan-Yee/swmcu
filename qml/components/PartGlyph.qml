import QtQuick

// Small stylised 2D illustration used in the parts library, inspector and
// empty states. Vector-drawn on a Canvas so it stays crisp on any DPI.
Item {
    id: root

    property string glyph: "led"
    property color accent: Theme.colors.accent
    property bool highlighted: false

    implicitWidth: 96
    implicitHeight: 68

    onGlyphChanged: canvas.requestPaint()
    onAccentChanged: canvas.requestPaint()
    onHighlightedChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    Connections {
        target: Theme
        function onChanged() { canvas.requestPaint() }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        renderStrategy: Canvas.Immediate

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = canvas.width
            var h = canvas.height
            if (w <= 0 || h <= 0)
                return
            var s = Math.min(w / 160, h / 110)
            ctx.save()
            ctx.translate((w - 160 * s) / 2, (h - 110 * s) / 2)
            ctx.scale(s, s)
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            var C = Theme.colors
            var surface = C.surfaceAlt
            var border = C.border
            var text = C.text
            var muted = C.textMuted
            var gold = "#e8c27a"
            var goldHi = "#f7e0af"
            var red = "#ef4444"
            var amber = "#f59e0b"
            var green = "#22c55e"
            var cyan = "#22d3ee"
            var blue = "#3b82f6"
            var violet = "#a78bfa"
            var pink = "#ec4899"
            var metal = "#cbd5e1"

            function roundRect(x, y, rw, rh, r) {
                ctx.beginPath()
                ctx.moveTo(x + r, y)
                ctx.arcTo(x + rw, y, x + rw, y + rh, r)
                ctx.arcTo(x + rw, y + rh, x, y + rh, r)
                ctx.arcTo(x, y + rh, x, y, r)
                ctx.arcTo(x, y, x + rw, y, r)
                ctx.closePath()
            }
            function lead(x1, y1, x2, y2) {
                ctx.strokeStyle = metal
                ctx.lineWidth = 4
                ctx.beginPath()
                ctx.moveTo(x1, y1)
                ctx.lineTo(x2, y2)
                ctx.stroke()
            }
            function glow(color, blur) {
                ctx.shadowColor = color
                ctx.shadowBlur = blur || 14
            }
            function noGlow() {
                ctx.shadowColor = "transparent"
                ctx.shadowBlur = 0
            }

            switch (root.glyph) {
            case "board":
            case "mcu": {
                roundRect(18, 20, 124, 70, 12)
                ctx.fillStyle = "#16336f"
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.22)"
                ctx.lineWidth = 2
                ctx.stroke()
                // traces
                ctx.strokeStyle = "rgba(125,211,252,0.35)"
                ctx.lineWidth = 2
                for (var i = 0; i < 5; ++i) {
                    ctx.beginPath()
                    ctx.moveTo(34, 34 + i * 10)
                    ctx.lineTo(56, 34 + i * 10)
                    ctx.lineTo(64, 40 + i * 10)
                    ctx.lineTo(94, 40 + i * 10)
                    ctx.stroke()
                }
                // chip
                glow(root.accent, 12)
                roundRect(64, 40, 42, 32, 6)
                ctx.fillStyle = "#0b1220"
                ctx.fill()
                noGlow()
                ctx.strokeStyle = root.accent
                ctx.lineWidth = 2
                ctx.stroke()
                ctx.fillStyle = gold
                for (var p = 0; p < 5; ++p) {
                    ctx.fillRect(62 + p * 8, 34, 5, 5)
                    ctx.fillRect(62 + p * 8, 73, 5, 5)
                }
                // header pads
                ctx.fillStyle = goldHi
                for (var g = 0; g < 7; ++g) {
                    ctx.beginPath()
                    ctx.arc(30, 30 + g * 8, 2.5, 0, Math.PI * 2)
                    ctx.arc(130, 30 + g * 8, 2.5, 0, Math.PI * 2)
                    ctx.fill()
                }
                ctx.fillStyle = cyan
                ctx.beginPath()
                ctx.arc(112, 74, 3, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            case "led": {
                lead(66, 78, 66, 96)
                lead(94, 78, 94, 96)
                ctx.fillStyle = "#111827"
                ctx.beginPath()
                ctx.ellipse(52, 76, 24, 7, 0, 0, Math.PI * 2)
                ctx.fill()
                glow(red, 20)
                ctx.fillStyle = red
                ctx.beginPath()
                ctx.arc(80, 54, 23, Math.PI, 0)
                ctx.lineTo(103, 76)
                ctx.lineTo(57, 76)
                ctx.closePath()
                ctx.fill()
                noGlow()
                ctx.fillStyle = "rgba(255,255,255,0.35)"
                ctx.beginPath()
                ctx.ellipse(72, 44, 8, 5, -0.5, 0, Math.PI * 2)
                ctx.fill()
                ctx.strokeStyle = "rgba(239,68,68,0.65)"
                ctx.lineWidth = 2.5
                ctx.beginPath()
                ctx.moveTo(112, 32)
                ctx.lineTo(122, 24)
                ctx.moveTo(116, 46)
                ctx.lineTo(128, 44)
                ctx.moveTo(54, 32)
                ctx.lineTo(44, 24)
                ctx.stroke()
                break
            }
            case "rgb": {
                lead(58, 80, 58, 96)
                lead(74, 82, 74, 98)
                lead(90, 82, 90, 98)
                lead(106, 80, 106, 96)
                var cols = [red, green, blue]
                for (var q = 0; q < 3; ++q) {
                    glow(cols[q], 16)
                    ctx.fillStyle = cols[q]
                    ctx.beginPath()
                    ctx.arc(70 + q * 10, 58, 8, 0, Math.PI * 2)
                    ctx.fill()
                }
                noGlow()
                ctx.strokeStyle = "rgba(255,255,255,0.42)"
                ctx.lineWidth = 2.5
                ctx.beginPath()
                ctx.arc(80, 58, 25, Math.PI, 0)
                ctx.stroke()
                ctx.fillStyle = "#0f172a"
                ctx.beginPath()
                ctx.ellipse(80, 82, 32, 7, 0, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            case "resistor": {
                lead(34, 56, 58, 56)
                lead(102, 56, 126, 56)
                roundRect(58, 42, 44, 28, 9)
                ctx.fillStyle = "#d8b98a"
                ctx.fill()
                ctx.strokeStyle = "rgba(0,0,0,0.25)"
                ctx.lineWidth = 1.5
                ctx.stroke()
                var bands = ["#ef4444", "#f59e0b", "#ef4444", "#e8c27a"]
                for (var b = 0; b < bands.length; ++b) {
                    ctx.fillStyle = bands[b]
                    ctx.fillRect(66 + b * 9, 43, 5, 26)
                }
                break
            }
            case "button": {
                lead(48, 82, 48, 96)
                lead(112, 82, 112, 96)
                roundRect(48, 46, 64, 40, 10)
                ctx.fillStyle = "#111827"
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.18)"
                ctx.lineWidth = 1.5
                ctx.stroke()
                glow(root.accent, 12)
                ctx.fillStyle = "#334155"
                ctx.beginPath()
                ctx.arc(80, 60, 22, 0, Math.PI * 2)
                ctx.fill()
                ctx.fillStyle = root.accent
                ctx.beginPath()
                ctx.arc(80, 54, 16, 0, Math.PI * 2)
                ctx.fill()
                noGlow()
                ctx.fillStyle = "rgba(255,255,255,0.35)"
                ctx.beginPath()
                ctx.ellipse(75, 48, 6, 3.5, -0.4, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            case "buzzer": {
                lead(64, 80, 64, 96)
                lead(96, 80, 96, 96)
                roundRect(48, 74, 64, 12, 5)
                ctx.fillStyle = "#1f2937"
                ctx.fill()
                glow("rgba(255,255,255,0.25)", 6)
                roundRect(48, 44, 64, 36, 8)
                ctx.fillStyle = "#111827"
                ctx.fill()
                noGlow()
                ctx.fillStyle = "#0b1220"
                ctx.beginPath()
                ctx.ellipse(80, 62, 15, 8, 0, 0, Math.PI * 2)
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.3)"
                ctx.lineWidth = 2
                ctx.beginPath()
                ctx.ellipse(80, 62, 15, 8, 0, 0, Math.PI * 2)
                ctx.stroke()
                ctx.strokeStyle = amber
                ctx.lineWidth = 2.5
                for (var wv = 0; wv < 2; ++wv) {
                    ctx.beginPath()
                    ctx.arc(80, 62, 24 + wv * 9, -0.6, 0.6)
                    ctx.stroke()
                }
                break
            }
            case "pot": {
                lead(58, 84, 58, 98)
                lead(80, 86, 80, 100)
                lead(102, 84, 102, 98)
                roundRect(50, 38, 60, 48, 10)
                ctx.fillStyle = "#1e3a8a"
                ctx.fill()
                ctx.strokeStyle = "rgba(147,197,253,0.4)"
                ctx.lineWidth = 1.5
                ctx.stroke()
                ctx.fillStyle = "#94a3b8"
                ctx.beginPath()
                ctx.arc(80, 58, 19, 0, Math.PI * 2)
                ctx.fill()
                ctx.fillStyle = "#0f172a"
                ctx.beginPath()
                ctx.arc(80, 58, 14, 0, Math.PI * 2)
                ctx.fill()
                ctx.strokeStyle = cyan
                ctx.lineWidth = 3
                ctx.beginPath()
                ctx.moveTo(80, 58)
                ctx.lineTo(89, 48)
                ctx.stroke()
                break
            }
            case "ldr": {
                lead(58, 82, 58, 98)
                lead(80, 84, 80, 100)
                lead(102, 82, 102, 98)
                roundRect(46, 34, 68, 52, 10)
                ctx.fillStyle = C.surface
                ctx.fill()
                ctx.strokeStyle = border
                ctx.lineWidth = 2
                ctx.stroke()
                ctx.strokeStyle = amber
                ctx.lineWidth = 3
                for (var z = 0; z < 3; ++z) {
                    ctx.beginPath()
                    ctx.moveTo(60, 48 + z * 9)
                    for (var xx = 0; xx <= 6; ++xx)
                        ctx.lineTo(60 + xx * 6, 48 + z * 9 + (xx % 2 === 0 ? -4 : 4))
                    ctx.stroke()
                }
                ctx.strokeStyle = "rgba(251,191,36,0.8)"
                ctx.lineWidth = 2.5
                ctx.beginPath()
                ctx.arc(123, 30, 10, Math.PI, Math.PI * 2)
                ctx.stroke()
                for (var r = 0; r < 3; ++r) {
                    var ang = Math.PI + 0.45 + r * 0.7
                    ctx.beginPath()
                    ctx.moveTo(123 + Math.cos(ang) * 14, 30 + Math.sin(ang) * 14)
                    ctx.lineTo(123 + Math.cos(ang) * 20, 30 + Math.sin(ang) * 20)
                    ctx.stroke()
                }
                break
            }
            case "temp": {
                lead(58, 82, 58, 98)
                lead(80, 84, 80, 100)
                lead(102, 82, 102, 98)
                roundRect(46, 34, 68, 52, 10)
                ctx.fillStyle = C.surface
                ctx.fill()
                ctx.strokeStyle = border
                ctx.lineWidth = 2
                ctx.stroke()
                ctx.fillStyle = "#1f2937"
                ctx.beginPath()
                ctx.arc(80, 56, 18, Math.PI, 0)
                ctx.lineTo(94, 72)
                ctx.lineTo(66, 72)
                ctx.closePath()
                ctx.fill()
                ctx.fillStyle = root.accent
                ctx.font = "bold 16px sans-serif"
                ctx.textAlign = "center"
                ctx.textBaseline = "middle"
                ctx.fillText("T", 80, 59)
                ctx.strokeStyle = red
                ctx.lineWidth = 3
                ctx.beginPath()
                ctx.moveTo(116, 72)
                ctx.lineTo(116, 48)
                ctx.stroke()
                ctx.fillStyle = red
                ctx.beginPath()
                ctx.arc(116, 76, 6, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            case "sevenseg": {
                roundRect(42, 16, 76, 80, 10)
                ctx.fillStyle = "#0b1220"
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.14)"
                ctx.lineWidth = 2
                ctx.stroke()
                var segOn = root.accent
                var segOff = "rgba(255,255,255,0.10)"
                var segs = [
                    ["h", 58, 30, 44], ["h", 58, 54, 44], ["h", 58, 78, 44],
                    ["v", 99, 32, 21], ["v", 99, 57, 21], ["v", 57, 57, 21], ["v", 57, 32, 21]
                ]
                for (var si = 0; si < segs.length; ++si) {
                    var sg = segs[si]
                    ctx.fillStyle = si === 0 || si === 1 || si === 2 || si === 4 || si === 6 ? segOn : segOff
                    if (si === 0 || si === 1 || si === 2 || si === 4 || si === 6)
                        ctx.shadowColor = segOn
                    else
                        ctx.shadowColor = "transparent"
                    ctx.shadowBlur = 8
                    if (sg[0] === "h") {
                        roundRect(sg[1], sg[2] - 3, sg[3], 6, 3)
                        ctx.fill()
                    } else {
                        roundRect(sg[1] - 3, sg[2], 6, sg[3], 3)
                        ctx.fill()
                    }
                }
                ctx.shadowColor = "transparent"
                ctx.shadowBlur = 0
                ctx.fillStyle = segOn
                ctx.beginPath()
                ctx.arc(106, 86, 4, 0, Math.PI * 2)
                ctx.fill()
                ctx.fillStyle = gold
                for (var sp = 0; sp < 6; ++sp) {
                    ctx.fillRect(46 + sp * 12, 98, 7, 5)
                }
                break
            }
            case "motor": {
                lead(48, 86, 48, 98)
                lead(112, 86, 112, 98)
                roundRect(48, 34, 64, 52, 14)
                ctx.fillStyle = "#334155"
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.25)"
                ctx.lineWidth = 2
                ctx.stroke()
                ctx.fillStyle = "#0f172a"
                ctx.beginPath()
                ctx.arc(80, 60, 22, 0, Math.PI * 2)
                ctx.fill()
                ctx.fillStyle = root.accent
                for (var bl = 0; bl < 4; ++bl) {
                    ctx.save()
                    ctx.translate(80, 60)
                    ctx.rotate(bl * Math.PI / 2 + 0.35)
                    ctx.beginPath()
                    ctx.ellipse(0, -11, 6, 11, 0, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.restore()
                }
                ctx.fillStyle = metal
                ctx.beginPath()
                ctx.arc(80, 60, 5, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            case "servo": {
                lead(58, 86, 58, 100)
                lead(80, 88, 80, 102)
                lead(102, 86, 102, 100)
                roundRect(46, 36, 68, 52, 9)
                ctx.fillStyle = "#1d4ed8"
                ctx.fill()
                ctx.strokeStyle = "rgba(191,219,254,0.4)"
                ctx.lineWidth = 1.5
                ctx.stroke()
                ctx.fillStyle = "#e2e8f0"
                ctx.beginPath()
                ctx.arc(80, 62, 11, 0, Math.PI * 2)
                ctx.fill()
                ctx.save()
                ctx.translate(80, 62)
                ctx.rotate(-0.55)
                ctx.fillStyle = "#f8fafc"
                roundRect(-5, -38, 10, 38, 5)
                ctx.fill()
                ctx.restore()
                ctx.fillStyle = root.accent
                ctx.beginPath()
                ctx.arc(80, 62, 5, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            default: {
                // Wire / generic fallback
                ctx.strokeStyle = root.accent
                ctx.lineWidth = 6
                ctx.beginPath()
                ctx.moveTo(36, 74)
                ctx.bezierCurveTo(64, 24, 96, 92, 124, 38)
                ctx.stroke()
                ctx.fillStyle = gold
                ctx.beginPath()
                ctx.arc(36, 74, 7, 0, Math.PI * 2)
                ctx.arc(124, 38, 7, 0, Math.PI * 2)
                ctx.fill()
                break
            }
            }
            ctx.restore()
        }
    }
}
