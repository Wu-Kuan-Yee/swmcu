import QtQuick
import QtQuick.Controls
import "../components"

// 2D top-down workbench used when swmcu is built without Qt Quick 3D (or on
// GPUs/platforms where 3D is unavailable). It shares the same Editor/Sim
// models and tool semantics as the 3D scene: select, drag, wire, solder, erase
// and push-button interaction all work here.
Item {
    id: root

    property real zoom: 1.0
    property real panX: 0.8
    property real panZ: -0.2
    property real baseScale: 36
    readonly property real pxPerCm: Math.max(8, baseScale * zoom)

    property var comps: []
    property var pins: []
    property var wires: []
    property var hoverInfo: ({})
    property var pressedButtons: Editor.pressedButtons

    property string pressKind: ""
    property string pressId: ""
    property string pressPin: ""
    property real pressScreenX: 0
    property real pressScreenY: 0
    property real pressWorldX: 0
    property real pressWorldZ: 0
    property bool pressMoved: false
    property bool panning: false
    property bool buttonHeld: false
    property string buttonHeldId: ""
    property real grabOffsetX: 0
    property real grabOffsetZ: 0
    property point panStartScreen: Qt.point(0, 0)
    property real panStartX: 0
    property real panStartZ: 0

    readonly property string wireStartKey: Editor.wireStartKey
    readonly property string selectedKind: Editor.selectedKind
    readonly property string selectedId: Editor.selectedId

    function css(c) {
        if (c === undefined || c === null)
            return "#22d3ee"
        if (typeof c === "string")
            return c
        return "rgba(" + Math.round(c.r * 255) + "," + Math.round(c.g * 255) + "," + Math.round(c.b * 255) + "," + Number(c.a) + ")"
    }

    function originX() { return width / 2 - panX * pxPerCm }
    function originY() { return height / 2 - panZ * pxPerCm }
    function sx(wx) { return originX() + wx * pxPerCm }
    function sy(wz) { return originY() + wz * pxPerCm }
    function wx(px) { return (px - originX()) / pxPerCm }
    function wz(py) { return (py - originY()) / pxPerCm }

    function refresh() {
        comps = Editor.componentsInfo()
        pins = Editor.pinsInfo()
        wires = Editor.wiresInfo()
        canvas.requestPaint()
    }

    function resetView() {
        zoom = 1.0
        panX = 0.8
        panZ = -0.25
        canvas.requestPaint()
    }

    function setView(name) {
        if (name === "top" || name === "perspective" || name === "front")
            resetView()
    }

    function zoomBy(factor) {
        if (factor <= 0)
            return
        zoom = Math.max(0.35, Math.min(4.0, zoom / factor))
        updateBaseScale()
        canvas.requestPaint()
    }

    function orbitBy(dyaw, dpitch) {
        panX = Math.max(-22, Math.min(22, panX + dyaw * 0.18))
        panZ = Math.max(-16, Math.min(16, panZ - dpitch * 0.10))
        canvas.requestPaint()
    }

    function focusSelection() {
        if (selectedKind === "component") {
            for (var i = 0; i < comps.length; ++i) {
                if (comps[i].id === selectedId) {
                    panX = comps[i].x
                    panZ = comps[i].z
                    zoom = Math.max(zoom, 1.5)
                    updateBaseScale()
                    canvas.requestPaint()
                    return
                }
            }
        }
        resetView()
    }

    function updateBaseScale() {
        baseScale = Math.max(18, Math.min(width / 19.5, height / 12.5))
    }

    function pinScreen(p) {
        return { x: sx(p.x), y: sy(p.z) }
    }

    function nearestPin(mx, my) {
        var best = null
        var bestD = Math.max(13, 0.42 * pxPerCm)
        for (var i = 0; i < pins.length; ++i) {
            var p = pins[i]
            var d = Math.hypot(sx(p.x) - mx, sy(p.z) - my)
            if (d < bestD) {
                bestD = d
                best = p
            }
        }
        return best
    }

    function wireControl(w) {
        var ax = sx(w.x1), ay = sy(w.z1)
        var bx = sx(w.x2), by = sy(w.z2)
        var d = Math.hypot(bx - ax, by - ay)
        var arch = Math.min(74, 20 + d * 0.16)
        return { ax: ax, ay: ay, bx: bx, by: by, cx: ax + (bx - ax) * 0.2, cy: Math.min(ay, by) - arch,
                 dx: ax + (bx - ax) * 0.8, dy: Math.min(ay, by) - arch }
    }

    function nearestWire(mx, my) {
        var best = null
        var bestD = 10
        for (var i = 0; i < wires.length; ++i) {
            var c = wireControl(wires[i])
            for (var s = 0; s <= 14; ++s) {
                var t = s / 14
                var it = 1 - t
                var x = it * it * it * c.ax + 3 * it * it * t * c.cx + 3 * it * t * t * c.dx + t * t * t * c.bx
                var y = it * it * it * c.ay + 3 * it * it * t * c.cy + 3 * it * t * t * c.dy + t * t * t * c.by
                var d = Math.hypot(x - mx, y - my)
                if (d < bestD) {
                    bestD = d
                    best = wires[i]
                }
            }
        }
        return best
    }

    function componentAt(worldX, worldZ) {
        for (var i = comps.length - 1; i >= 0; --i) {
            var c = comps[i]
            var dx = worldX - c.x
            var dz = worldZ - c.z
            var r = c.rotation * Math.PI / 180
            var lx = dx * Math.cos(r) - dz * Math.sin(r)
            var lz = dx * Math.sin(r) + dz * Math.cos(r)
            if (Math.abs(lx) <= (c.width || 1.6) * 0.5 + 0.25 && Math.abs(lz) <= (c.depth || 1.4) * 0.5 + 0.25)
                return c
        }
        return null
    }

    function hitAt(mx, my) {
        var pin = nearestPin(mx, my)
        if (pin && (Editor.tool === "wire" || Editor.tool === "solder"))
            return { kind: "pin", pin: pin, comp: null, wire: null }
        var wire = nearestWire(mx, my)
        if (wire && (Editor.tool === "wire" || Editor.tool === "solder" || Editor.tool === "erase" || Editor.tool === "select"))
            return { kind: "wire", pin: pin, comp: null, wire: wire }
        var c = componentAt(wx(mx), wz(my))
        if (c)
            return { kind: "component", pin: null, comp: c, wire: null }
        return { kind: "empty", pin: null, comp: null, wire: null }
    }

    function pinName(compId) {
        for (var i = 0; i < comps.length; ++i) {
            if (comps[i].id === compId)
                return qsTr(comps[i].nameKey || "")
        }
        return compId
    }

    function updateHover(mx, my) {
        var p = nearestPin(mx, my)
        if (p) {
            var meta = Editor.pinMeta(p.componentId, p.pinId)
            hoverInfo = {
                visible: true,
                x: mx,
                y: my,
                compId: p.componentId,
                pinId: p.pinId,
                label: p.label,
                comp: qsTr(meta.componentNameKey || p.componentId),
                kind: p.kind,
                adc: p.adcChannel,
                powerRole: p.powerRole || ""
            }
        } else if (hoverInfo.visible !== false) {
            hoverInfo = { visible: false }
        }
    }

    MouseArea {
        id: input
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        cursorShape: {
            if (root.panning)
                return Qt.ClosedHandCursor
            if (root.pressKind === "component" && root.pressMoved)
                return Qt.ClosedHandCursor
            if (Editor.tool === "wire" || Editor.tool === "solder")
                return Qt.CrossCursor
            if (root.hoverInfo.visible)
                return Qt.PointingHandCursor
            return Qt.ArrowCursor
        }

        onPressed: function(mouse) {
            root.refresh()
            root.pressScreenX = mouse.x
            root.pressScreenY = mouse.y
            root.pressMoved = false
            root.pressWorldX = root.wx(mouse.x)
            root.pressWorldZ = root.wz(mouse.y)
            root.pressKind = ""
            root.pressId = ""
            root.pressPin = ""
            root.buttonHeld = false
            root.buttonHeldId = ""

            if (mouse.button !== Qt.LeftButton) {
                root.panning = true
                root.panStartScreen = Qt.point(mouse.x, mouse.y)
                root.panStartX = root.panX
                root.panStartZ = root.panZ
                return
            }

            var hit = root.hitAt(mouse.x, mouse.y)
            root.pressKind = hit.kind
            if (hit.kind === "pin") {
                root.pressId = hit.pin.componentId
                root.pressPin = hit.pin.pinId
            } else if (hit.kind === "wire") {
                root.pressId = hit.wire.id
            } else if (hit.kind === "component") {
                root.pressId = hit.comp.id
                root.grabOffsetX = root.wx(mouse.x) - hit.comp.x
                root.grabOffsetZ = root.wz(mouse.y) - hit.comp.z
                if (Editor.tool === "select" && hit.comp.kind === "button") {
                    root.buttonHeld = true
                    root.buttonHeldId = hit.comp.id
                    Editor.setButtonPressed(hit.comp.id, true)
                }
            } else if (Editor.tool === "select") {
                root.panning = true
                root.panStartScreen = Qt.point(mouse.x, mouse.y)
                root.panStartX = root.panX
                root.panStartZ = root.panZ
            }
            root.updateHover(mouse.x, mouse.y)
        }

        onPositionChanged: function(mouse) {
            root.updateHover(mouse.x, mouse.y)
            if (!pressed) {
                canvas.requestPaint()
                return
            }
            var dx = mouse.x - root.pressScreenX
            var dy = mouse.y - root.pressScreenY
            var dist = Math.hypot(dx, dy)
            if (dist > 5)
                root.pressMoved = true

            if (root.panning) {
                root.panX = root.panStartX - (mouse.x - root.panStartScreen.x) / root.pxPerCm
                root.panZ = root.panStartZ - (mouse.y - root.panStartScreen.y) / root.pxPerCm
                canvas.requestPaint()
                return
            }

            if (root.pressKind === "component" && Editor.tool === "select" && root.pressMoved) {
                if (root.buttonHeld) {
                    Editor.setButtonPressed(root.buttonHeldId, false)
                    root.buttonHeld = false
                }
                if (!root.dragActive) {
                    root.dragActive = true
                    Editor.beginMove(root.pressId)
                }
                var nx = root.wx(mouse.x) - root.grabOffsetX
                var nz = root.wz(mouse.y) - root.grabOffsetZ
                if (App.snapToGrid) {
                    nx = Math.round(nx / 0.25) * 0.25
                    nz = Math.round(nz / 0.25) * 0.25
                }
                Editor.moveComponent(root.pressId, nx, nz)
                root.refresh()
            }
        }

        onReleased: function(mouse) {
            var moved = root.pressMoved
            if (root.buttonHeld) {
                Editor.setButtonPressed(root.buttonHeldId, false)
                root.buttonHeld = false
            }
            if (root.dragActive) {
                root.dragActive = false
                Editor.endMove()
                root.refresh()
            }
            if (root.panning) {
                root.panning = false
                if (!moved && mouse.button === Qt.LeftButton && Editor.tool === "select")
                    Editor.clearSelection()
                return
            }

            if (mouse.button !== Qt.LeftButton)
                return

            var tool = Editor.tool
            if (tool === "wire") {
                if (root.pressKind === "pin" && !moved)
                    Editor.toggleWirePin(root.pressId, root.pressPin)
                else if (root.pressKind === "empty" && !moved)
                    Editor.cancelWire()
            } else if (tool === "solder") {
                if (!moved) {
                    if (root.pressKind === "pin")
                        Editor.solderAtPin(root.pressId, root.pressPin)
                    else if (root.pressKind === "wire")
                        Editor.toggleSolder(root.pressId)
                }
            } else if (tool === "erase") {
                if (!moved) {
                    if (root.pressKind === "wire")
                        Editor.eraseObject("wire", root.pressId)
                    else if (root.pressKind === "component")
                        Editor.eraseObject("component", root.pressId)
                }
            } else {
                if (!moved) {
                    if (root.pressKind === "component")
                        Editor.selectObject("component", root.pressId)
                    else if (root.pressKind === "wire")
                        Editor.selectObject("wire", root.pressId)
                }
            }
            root.pressKind = ""
            root.pressId = ""
            root.pressPin = ""
            root.refresh()
        }

        onExited: {
            if (!pressed) {
                root.hoverInfo = { visible: false }
                canvas.requestPaint()
            }
        }

        onWheel: function(wheel) {
            var oldPx = root.pxPerCm
            var worldX = root.wx(wheel.x)
            var worldZ = root.wz(wheel.y)
            var factor = wheel.angleDelta.y > 0 ? 1.12 : 1 / 1.12
            root.zoom = Math.max(0.35, Math.min(4.0, root.zoom * factor))
            root.updateBaseScale()
            var newPx = root.pxPerCm
            root.panX = worldX - (wheel.x - root.width / 2) / newPx
            root.panZ = worldZ - (wheel.y - root.height / 2) / newPx
            canvas.requestPaint()
            wheel.accepted = true
        }
    }

    property bool dragActive: false

    // Keep live state and animated parts painting while visible.
    Timer {
        interval: 50
        repeat: true
        running: root.visible
        onTriggered: {
            if (root.visible)
                root.refresh()
        }
    }

    Connections {
        target: Editor
        function onCircuitChanged() { root.refresh() }
        function onSelectionChanged() { root.refresh() }
        function onWireStartChanged() { root.refresh() }
        function onToolChanged() { root.refresh() }
    }
    Connections {
        target: Theme
        function onChanged() { root.refresh() }
    }
    onWidthChanged: { updateBaseScale(); canvas.requestPaint() }
    onHeightChanged: { updateBaseScale(); canvas.requestPaint() }
    onVisibleChanged: if (visible) refresh()
    Component.onCompleted: { updateBaseScale(); refresh() }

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
            var C = Theme.colors
            var px = root.pxPerCm
            var t = Date.now() / 1000

            // Workbench mat.
            var matX = 10, matY = 10, matW = w - 20, matH = h - 20
            ctx.save()
            ctx.beginPath()
            ctx.moveTo(matX + 20, matY)
            ctx.arcTo(matX + matW, matY, matX + matW, matY + matH, 20)
            ctx.arcTo(matX + matW, matY + matH, matX, matY + matH, 20)
            ctx.arcTo(matX, matY + matH, matX, matY, 20)
            ctx.arcTo(matX, matY, matX + matW, matY, 20)
            ctx.closePath()
            ctx.fillStyle = root.css(C.desk)
            ctx.fill()
            ctx.strokeStyle = root.css(C.border)
            ctx.lineWidth = 1
            ctx.stroke()
            ctx.clip()

            // Grid.
            if (App.showGrid) {
                ctx.strokeStyle = root.css(C.grid)
                ctx.lineWidth = 1
                var gx0 = Math.floor(root.wx(0))
                var gx1 = Math.ceil(root.wx(w))
                var gz0 = Math.floor(root.wz(0))
                var gz1 = Math.ceil(root.wz(h))
                for (var gx = gx0; gx <= gx1; ++gx) {
                    ctx.beginPath()
                    ctx.moveTo(root.sx(gx), 0)
                    ctx.lineTo(root.sx(gx), h)
                    ctx.stroke()
                }
                for (var gz = gz0; gz <= gz1; ++gz) {
                    ctx.beginPath()
                    ctx.moveTo(0, root.sy(gz))
                    ctx.lineTo(w, root.sy(gz))
                    ctx.stroke()
                }
            }

            var comps = root.comps
            var states = Sim.deviceStates || {}
            var startKey = root.wireStartKey
            var startComp = "", startPin = ""
            if (startKey.length > 0) {
                var sp = startKey.split("|")
                startComp = sp[0]
                startPin = sp[1]
            }

            // Board(s) first.
            for (var bi = 0; bi < comps.length; ++bi) {
                var c = comps[bi]
                if (!c.isBoard)
                    continue
                var cxp = root.sx(c.x)
                var cyp = root.sy(c.z)
                var bw = (c.width || 8.6) * px
                var bd = (c.depth || 5.4) * px
                ctx.save()
                ctx.translate(cxp, cyp)
                ctx.rotate(-c.rotation * Math.PI / 180)
                // Shadow.
                ctx.fillStyle = "rgba(0,0,0,0.28)"
                root.roundRect(ctx, -bw / 2 + 3, -bd / 2 + 6, bw, bd, 12)
                ctx.fill()
                // PCB.
                var grad = ctx.createLinearGradient(-bw / 2, -bd / 2, bw / 2, bd / 2)
                grad.addColorStop(0, root.css(c.color || "#16336f"))
                grad.addColorStop(1, "#0b1a3a")
                root.roundRect(ctx, -bw / 2, -bd / 2, bw, bd, 12)
                ctx.fillStyle = grad
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.26)"
                ctx.lineWidth = 1.5
                ctx.stroke()
                // Header strips.
                ctx.fillStyle = "rgba(8,12,22,0.85)"
                root.roundRect(ctx, -bw / 2 + 8, -bd / 2 + 10, 12, bd - 20, 4)
                ctx.fill()
                root.roundRect(ctx, bw / 2 - 20, -bd / 2 + 10, 12, bd - 20, 4)
                ctx.fill()
                // MCU chip.
                var chipW = bw * 0.26
                var chipH = bd * 0.30
                ctx.fillStyle = "#101a2c"
                root.roundRect(ctx, -chipW / 2, -chipH / 2, chipW, chipH, 6)
                ctx.fill()
                ctx.strokeStyle = "rgba(255,255,255,0.24)"
                ctx.lineWidth = 1
                ctx.stroke()
                ctx.fillStyle = "#e8c27a"
                for (var k = 0; k < 8; ++k) {
                    ctx.fillRect(-chipW / 2 + 6 + k * (chipW - 12) / 7 - 2, -chipH / 2 - 4, 4, 4)
                    ctx.fillRect(-chipW / 2 + 6 + k * (chipW - 12) / 7 - 2, chipH / 2, 4, 4)
                }
                ctx.fillStyle = root.css(C.text)
                ctx.textAlign = "center"
                ctx.textBaseline = "middle"
                ctx.font = "600 " + Math.max(9, Math.min(14, px * 0.42)) + "px '" + Theme.fontMono + "'"
                ctx.fillText((Library.board(c.partId).mcu || "MCU"), 0, 0)
                ctx.fillStyle = "rgba(226,232,240,0.72)"
                ctx.font = "600 " + Math.max(10, Math.min(16, px * 0.45)) + "px '" + Theme.fontDisplay + "'"
                ctx.fillText(qsTr(c.nameKey), 0, -bd / 2 + 22)
                if (c.selected) {
                    ctx.strokeStyle = root.css(C.accent)
                    ctx.lineWidth = 2.5
                    root.roundRect(ctx, -bw / 2 - 6, -bd / 2 - 6, bw + 12, bd + 12, 15)
                    ctx.stroke()
                }
                ctx.restore()
            }

            // Parts.
            for (var pi = 0; pi < comps.length; ++pi) {
                var p = comps[pi]
                if (p.isBoard)
                    continue
                var pxs = root.sx(p.x)
                var pys = root.sy(p.z)
                var st = states[p.id] || {}
                ctx.save()
                ctx.translate(pxs, pys)
                ctx.rotate(-p.rotation * Math.PI / 180)
                var acc = root.css(p.accent || C.accent)
                // Hover/selection base.
                if (p.selected) {
                    ctx.shadowColor = root.css(C.accent)
                    ctx.shadowBlur = 16
                    ctx.fillStyle = root.css(C.accentSoft)
                    root.roundRect(ctx, -px * 1.1, -px * 0.9, px * 2.2, px * 1.8, 12)
                    ctx.fill()
                    ctx.shadowBlur = 0
                    ctx.strokeStyle = root.css(C.accent)
                    ctx.lineWidth = 2
                    root.roundRect(ctx, -px * 1.1, -px * 0.9, px * 2.2, px * 1.8, 12)
                    ctx.stroke()
                }
                var kind = p.kind || p.partId
                if (kind === "led") {
                    var ledCol = root.colorFor(p.props.color || "red")
                    ctx.strokeStyle = "#cbd5e1"
                    ctx.lineWidth = 3
                    ctx.beginPath()
                    ctx.moveTo(-px * 0.2, px * 0.28)
                    ctx.lineTo(-px * 0.2, px * 0.55)
                    ctx.moveTo(px * 0.2, px * 0.28)
                    ctx.lineTo(px * 0.2, px * 0.55)
                    ctx.stroke()
                    ctx.fillStyle = "#0f172a"
                    ctx.beginPath()
                    ctx.ellipse(0, px * 0.28, px * 0.5, px * 0.16, 0, 0, Math.PI * 2)
                    ctx.fill()
                    if (st.on) {
                        ctx.shadowColor = ledCol
                        ctx.shadowBlur = 26
                    }
                    ctx.fillStyle = ledCol
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.46, Math.PI, 0)
                    ctx.lineTo(px * 0.46, px * 0.28)
                    ctx.lineTo(-px * 0.46, px * 0.28)
                    ctx.closePath()
                    ctx.fill()
                    ctx.shadowBlur = 0
                    ctx.fillStyle = "rgba(255,255,255,0.38)"
                    ctx.beginPath()
                    ctx.ellipse(-px * 0.16, -px * 0.2, px * 0.15, px * 0.09, -0.5, 0, Math.PI * 2)
                    ctx.fill()
                } else if (kind === "resistor") {
                    ctx.strokeStyle = "#cbd5e1"
                    ctx.lineWidth = 3
                    ctx.beginPath()
                    ctx.moveTo(-px * 1.0, 0)
                    ctx.lineTo(-px * 0.55, 0)
                    ctx.moveTo(px * 0.55, 0)
                    ctx.lineTo(px * 1.0, 0)
                    ctx.stroke()
                    ctx.fillStyle = "#d8b98a"
                    root.roundRect(ctx, -px * 0.55, -px * 0.26, px * 1.1, px * 0.52, 7)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(0,0,0,0.28)"
                    ctx.lineWidth = 1
                    ctx.stroke()
                    var ringCols = ["#ef4444", "#f59e0b", "#ef4444", "#e8c27a"]
                    for (var rb = 0; rb < ringCols.length; ++rb) {
                        ctx.fillStyle = ringCols[rb]
                        ctx.fillRect(-px * 0.34 + rb * px * 0.19, -px * 0.26, px * 0.09, px * 0.52)
                    }
                } else if (kind === "button") {
                    var pressed = Editor.pressedButtons[p.id] === true
                    // Base and legs.
                    ctx.fillStyle = "#111827"
                    root.roundRect(ctx, -px * 0.5, -px * 0.5, px, px, 8)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(255,255,255,0.18)"
                    ctx.lineWidth = 1.5
                    ctx.stroke()
                    ctx.fillStyle = "#334155"
                    ctx.beginPath()
                    ctx.arc(0, -px * 0.04, px * 0.34, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.fillStyle = acc
                    ctx.beginPath()
                    ctx.arc(0, pressed ? px * 0.01 : -px * 0.08, px * 0.26, 0, Math.PI * 2)
                    ctx.fill()
                    if (pressed) {
                        ctx.strokeStyle = root.css(C.accent)
                        ctx.lineWidth = 2.5
                        ctx.beginPath()
                        ctx.arc(0, 0, px * 0.6, 0, Math.PI * 2)
                        ctx.stroke()
                    }
                } else if (kind === "buzzer") {
                    ctx.fillStyle = "#1f2937"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.55, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(255,255,255,0.22)"
                    ctx.lineWidth = 2
                    ctx.stroke()
                    ctx.fillStyle = "#0b1220"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.22, 0, Math.PI * 2)
                    ctx.fill()
                    if (st.on) {
                        ctx.strokeStyle = root.css(C.warning)
                        ctx.lineWidth = 2.5
                        for (var bwv = 0; bwv < 3; ++bwv) {
                            ctx.beginPath()
                            ctx.arc(0, 0, px * (0.7 + 0.14 * bwv) + Math.sin(t * 6) * 2, -0.6, 0.6)
                            ctx.stroke()
                        }
                    }
                } else if (kind === "potentiometer") {
                    ctx.fillStyle = "#1e3a8a"
                    root.roundRect(ctx, -px * 0.52, -px * 0.52, px * 1.04, px * 1.04, 9)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(147,197,253,0.4)"
                    ctx.lineWidth = 1.5
                    ctx.stroke()
                    ctx.fillStyle = "#94a3b8"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.36, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.fillStyle = "#0f172a"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.27, 0, Math.PI * 2)
                    ctx.fill()
                    var val = Number(p.props.value !== undefined ? p.props.value : 0.5)
                    var ang = -Math.PI * 0.75 + val * Math.PI * 1.5
                    ctx.strokeStyle = root.css(C.accent)
                    ctx.lineWidth = 3
                    ctx.beginPath()
                    ctx.moveTo(0, 0)
                    ctx.lineTo(Math.cos(ang) * px * 0.23, Math.sin(ang) * px * 0.23)
                    ctx.stroke()
                } else if (kind === "seven_segment") {
                    ctx.fillStyle = "#0b1220"
                    root.roundRect(ctx, -px * 0.7, -px * 0.95, px * 1.4, px * 1.9, 8)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(255,255,255,0.14)"
                    ctx.lineWidth = 1.5
                    ctx.stroke()
                    ctx.fillStyle = root.css(C.accent)
                    ctx.font = "700 " + Math.round(px * 0.95) + "px '" + Theme.fontMono + "'"
                    ctx.textAlign = "center"
                    ctx.textBaseline = "middle"
                    ctx.fillText(st.segments ? "8." : "–", 0, 0)
                } else if (kind === "rgb_led") {
                    var cols = ["#ef4444", "#22c55e", "#3b82f6"]
                    var flags = [st.r === true, st.g === true, st.b === true]
                    ctx.fillStyle = "#0f172a"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.6, 0, Math.PI * 2)
                    ctx.fill()
                    for (var rc = 0; rc < 3; ++rc) {
                        ctx.fillStyle = cols[rc]
                        ctx.globalAlpha = flags[rc] ? 1.0 : 0.25
                        ctx.beginPath()
                        ctx.arc((rc - 1) * px * 0.26, 0, px * 0.2, 0, Math.PI * 2)
                        ctx.fill()
                    }
                    ctx.globalAlpha = 1.0
                    ctx.strokeStyle = "rgba(255,255,255,0.35)"
                    ctx.lineWidth = 2
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.62, 0, Math.PI * 2)
                    ctx.stroke()
                } else if (kind === "dc_motor") {
                    ctx.fillStyle = "#334155"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.58, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(255,255,255,0.24)"
                    ctx.lineWidth = 2
                    ctx.stroke()
                    ctx.save()
                    ctx.rotate(st.on ? t * 8 : 0.3)
                    ctx.fillStyle = root.css(C.accent)
                    for (var mb = 0; mb < 4; ++mb) {
                        ctx.rotate(Math.PI / 2)
                        ctx.beginPath()
                        ctx.ellipse(0, -px * 0.28, px * 0.15, px * 0.26, 0, 0, Math.PI * 2)
                        ctx.fill()
                    }
                    ctx.restore()
                    ctx.fillStyle = "#cbd5e1"
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.12, 0, Math.PI * 2)
                    ctx.fill()
                } else if (kind === "servo") {
                    ctx.fillStyle = "#1d4ed8"
                    root.roundRect(ctx, -px * 0.66, -px * 0.62, px * 1.32, px * 1.24, 8)
                    ctx.fill()
                    ctx.strokeStyle = "rgba(191,219,254,0.4)"
                    ctx.lineWidth = 1.5
                    ctx.stroke()
                    ctx.save()
                    ctx.translate(0, 0)
                    ctx.rotate(((st.angle !== undefined ? st.angle : 90) - 90) * Math.PI / 180)
                    ctx.fillStyle = "#f8fafc"
                    root.roundRect(ctx, -px * 0.1, -px * 1.05, px * 0.2, px * 1.05, 5)
                    ctx.fill()
                    ctx.restore()
                    ctx.fillStyle = root.css(C.accent)
                    ctx.beginPath()
                    ctx.arc(0, 0, px * 0.16, 0, Math.PI * 2)
                    ctx.fill()
                } else {
                    // Modules: LDR, temperature sensor, future parts.
                    ctx.fillStyle = root.css(C.surface)
                    root.roundRect(ctx, -px * 0.72, -px * 0.62, px * 1.44, px * 1.24, 9)
                    ctx.fill()
                    ctx.strokeStyle = root.css(C.border)
                    ctx.lineWidth = 1.5
                    ctx.stroke()
                    ctx.fillStyle = kind === "temperature_sensor" ? "#ef4444" : "#f59e0b"
                    ctx.beginPath()
                    ctx.arc(0, -px * 0.08, px * 0.26, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.fillStyle = root.css(C.text)
                    ctx.font = "600 " + Math.round(px * 0.36) + "px '" + Theme.fontMono + "'"
                    ctx.textAlign = "center"
                    ctx.textBaseline = "middle"
                    ctx.fillText(kind === "temperature_sensor" ? "T" : "LDR", 0, px * 0.38)
                }
                // Name label.
                if (kind !== "led" && kind !== "resistor" && kind !== "button") {
                    ctx.fillStyle = root.css(C.textSecondary)
                    ctx.font = "500 " + Math.max(9, Math.min(12, px * 0.34)) + "px '" + Theme.fontText + "'"
                    ctx.textAlign = "center"
                    ctx.textBaseline = "top"
                    ctx.fillText(qsTr(p.nameKey || ""), 0, px * 0.72)
                }
                ctx.restore()
            }

            // Wires.
            for (var wi = 0; wi < root.wires.length; ++wi) {
                var wr = root.wires[wi]
                var ctrl = root.wireControl(wr)
                // Outline.
                ctx.strokeStyle = "rgba(4,8,16,0.55)"
                ctx.lineWidth = wr.selected ? 7 : 5
                ctx.lineCap = "round"
                ctx.beginPath()
                ctx.moveTo(ctrl.ax, ctrl.ay)
                ctx.bezierCurveTo(ctrl.cx, ctrl.cy, ctrl.dx, ctrl.dy, ctrl.bx, ctrl.by)
                ctx.stroke()
                if (wr.selected) {
                    ctx.shadowColor = root.css(C.accent)
                    ctx.shadowBlur = 14
                }
                ctx.strokeStyle = wr.color || "#e2e8f0"
                ctx.lineWidth = wr.selected ? 4 : 2.6
                ctx.beginPath()
                ctx.moveTo(ctrl.ax, ctrl.ay)
                ctx.bezierCurveTo(ctrl.cx, ctrl.cy, ctrl.dx, ctrl.dy, ctrl.bx, ctrl.by)
                ctx.stroke()
                ctx.shadowBlur = 0
                if (wr.soldered) {
                    for (var e = 0; e < 2; ++e) {
                        var ex = e === 0 ? ctrl.ax : ctrl.bx
                        var ey = e === 0 ? ctrl.ay : ctrl.by
                        ctx.fillStyle = "#cbd5e1"
                        ctx.beginPath()
                        ctx.arc(ex, ey, 4.5, 0, Math.PI * 2)
                        ctx.fill()
                        ctx.fillStyle = "rgba(255,255,255,0.8)"
                        ctx.beginPath()
                        ctx.arc(ex - 1.2, ey - 1.2, 1.6, 0, Math.PI * 2)
                        ctx.fill()
                    }
                }
            }

            // Wire preview.
            if (startKey.length > 0) {
                var start = null
                for (var si = 0; si < root.pins.length; ++si) {
                    if (root.pins[si].componentId === startComp && root.pins[si].pinId === startPin) {
                        start = root.pins[si]
                        break
                    }
                }
                if (start) {
                    var targetX = input.mouseX
                    var targetY = input.mouseY
                    if (root.hoverInfo.visible) {
                        targetX = root.hoverInfo.x
                        targetY = root.hoverInfo.y
                    } else {
                        targetX = root.sx(start.x) + (targetX - root.sx(start.x)) * 0.7
                        targetY = root.sy(start.z) + (targetY - root.sy(start.z)) * 0.7
                    }
                    ctx.strokeStyle = root.css(C.accent)
                    ctx.lineWidth = 2
                    ctx.setLineDash([5, 5])
                    ctx.beginPath()
                    ctx.moveTo(root.sx(start.x), root.sy(start.z))
                    ctx.lineTo(targetX, targetY)
                    ctx.stroke()
                    ctx.setLineDash([])
                }
            }

            // Pins on top.
            var wireTool = Editor.tool === "wire"
            var solderTool = Editor.tool === "solder"
            for (var pj = 0; pj < root.pins.length; ++pj) {
                var pin = root.pins[pj]
                var px2 = root.sx(pin.x)
                var py2 = root.sy(pin.z)
                var isStart = startKey.length > 0 && pin.componentId === startComp && pin.pinId === startPin
                var isHover = root.hoverInfo.visible === true && root.hoverInfo.compId === pin.componentId
                    && root.hoverInfo.pinId === pin.pinId
                var r = pin.isBoard ? 4.2 : 3.4
                if (isStart || isHover) {
                    ctx.fillStyle = root.css(C.accentSoft)
                    ctx.beginPath()
                    ctx.arc(px2, py2, 11, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.strokeStyle = root.css(C.accent)
                    ctx.lineWidth = 1.8
                    ctx.beginPath()
                    ctx.arc(px2, py2, 9, 0, Math.PI * 2)
                    ctx.stroke()
                } else if (wireTool || solderTool) {
                    ctx.strokeStyle = "rgba(232,194,122,0.32)"
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.arc(px2, py2, r + 3.5, 0, Math.PI * 2)
                    ctx.stroke()
                }
                ctx.fillStyle = pin.kind === "power" ? "#94a3b8" : "#e8c27a"
                ctx.beginPath()
                ctx.arc(px2, py2, r, 0, Math.PI * 2)
                ctx.fill()
                ctx.fillStyle = "rgba(15,23,42,0.85)"
                ctx.beginPath()
                ctx.arc(px2, py2, r * 0.36, 0, Math.PI * 2)
                ctx.fill()
            }

            ctx.restore()
        }
    }

    function roundRect(ctx, x, y, w, h, r) {
        var rr = Math.min(r, w / 2, h / 2)
        ctx.beginPath()
        ctx.moveTo(x + rr, y)
        ctx.arcTo(x + w, y, x + w, y + h, rr)
        ctx.arcTo(x + w, y + h, x, y + h, rr)
        ctx.arcTo(x, y + h, x, y, rr)
        ctx.arcTo(x, y, x + w, y, rr)
        ctx.closePath()
    }

    function colorFor(name) {
        switch (name) {
        case "red": return "#ef4444"
        case "green": return "#22c55e"
        case "blue": return "#3b82f6"
        case "amber": return "#f59e0b"
        case "white": return "#f8fafc"
        case "cyan": return "#22d3ee"
        default: return "#22d3ee"
        }
    }

    // Hover pin tooltip.
    Rectangle {
        visible: root.hoverInfo.visible === true
        x: Math.min(root.width - width - 10, Math.max(10, (root.hoverInfo.x || 0) + 14))
        y: Math.min(root.height - height - 10, Math.max(10, (root.hoverInfo.y || 0) + 16))
        width: tipRow.implicitWidth + 20
        height: tipRow.implicitHeight + 14
        radius: 9
        color: Theme.colors.glass
        border.width: 1
        border.color: Theme.colors.borderStrong
        z: 30
        enabled: false

        Row {
            id: tipRow
            anchors.centerIn: parent
            spacing: 6
            Text {
                text: root.hoverInfo.label || ""
                color: Theme.colors.accent
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            Text {
                text: (root.hoverInfo.comp || "") + " · " + (root.hoverInfo.kind === "power" ? qsTr("inspector.hint.power")
                      : root.hoverInfo.kind === "analog" || root.hoverInfo.adc >= 0 ? qsTr("inspector.hint.analog") : qsTr("inspector.hint.gpio"))
                color: Theme.colors.textSecondary
                font.family: Theme.fontText
                font.pixelSize: 11
            }
        }
    }
}
