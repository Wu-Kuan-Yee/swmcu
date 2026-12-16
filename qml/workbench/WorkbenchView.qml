import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Swmcu.Scene 1.0
import "WorkbenchMath.js" as M

// The 3D workbench: a lit electronics lab desk with the MCU board, components,
// jumper wires and a complete pointer interaction model (orbit / pan / zoom,
// selection, dragging, wiring, soldering, erasing, button press-and-hold).
Item {
    id: root
    anchors.fill: parent
    clip: true

    // ------------------------------------------------------------------
    // Public API (used by WorkbenchPage)
    // ------------------------------------------------------------------
    readonly property string viewName: camViewName

    function defaultYaw() {
        return root.touchLike ? -14 : -20;
    }

    function defaultPitch() {
        return root.touchLike ? 42 : 34;
    }

    function resetView() {
        root.camViewName = "perspective";
        var t = root.computeDefaultTarget();
        var d = root.computeFitDist();
        root.fitRef = d;
        root.animateCamera(root.defaultYaw(), root.defaultPitch(), d, t.x, 0.35, t.z);
    }

    function setView(name) {
        var n = String(name || "").toLowerCase();
        if (n !== "perspective" && n !== "top" && n !== "front" && n !== "back" && n !== "left"
                && n !== "right")
            n = "perspective";
        var t = root.computeDefaultTarget();
        var fit = root.computeFitDist();
        var yaw = root.defaultYaw();
        var pitch = root.defaultPitch();
        var dist = fit;
        var ty = 0.35;
        if (n === "top") {
            yaw = 0;
            pitch = 89.5;
            dist = M.clamp(Math.max(fit * 0.88, root.computeTopFitDist()), 8, 46);
            ty = 0.2;
        } else if (n === "front") {
            yaw = 0;
            pitch = 14;
            dist = M.clamp(fit * (root.touchLike ? 0.98 : 0.9), 8, 46);
            ty = 0.7;
        } else if (n === "back") {
            yaw = 180;
            pitch = 14;
            dist = M.clamp(fit * (root.touchLike ? 0.98 : 0.9), 8, 46);
            ty = 0.7;
        } else if (n === "left") {
            yaw = -90;
            pitch = 16;
            dist = M.clamp(fit * 0.86, 8, 46);
            ty = 0.7;
        } else if (n === "right") {
            yaw = 90;
            pitch = 16;
            dist = M.clamp(fit * 0.86, 8, 46);
            ty = 0.7;
        }
        root.camViewName = n;
        root.fitRef = fit;
        root.animateCamera(yaw, pitch, dist, t.x, ty, t.z);
    }

    function zoomBy(factor) {
        var f = Number(factor);
        if (!isFinite(f) || f <= 0)
            return;
        root.camDist = M.clamp(root.camDist * f, 8, 46);
    }

    function orbitBy(deltaYaw, deltaPitch) {
        root.smoothing = false;
        smoothTimer.stop();
        var y = Number(deltaYaw) || 0;
        var p = Number(deltaPitch) || 0;
        root.camYaw = root.normalizeYaw(root.camYaw + y);
        root.camPitch = M.clamp(root.camPitch + p, -8, 89.5);
        root.camViewName = "";
    }

    function focusSelection() {
        var sel = Editor.selection;
        var comp = null;
        var wire = null;
        if (sel && sel.type === "component" && sel.id)
            comp = root.compById(String(sel.id));
        else if (sel && sel.type === "wire" && sel.id)
            wire = root.wireById(String(sel.id));

        if (!comp && !wire) {
            root.resetView();
            return;
        }
        var tx = root.camTx;
        var tz = root.camTz;
        var ty = 0.42;
        var dist = 12;
        var pitch = root.camPitch;
        if (pitch < 16)
            pitch = 30;
        var aspect = Math.max(0.35, root.width / Math.max(root.height, 1));
        var tanV = Math.tan(M.deg2rad(root.fov * 0.5));
        if (comp) {
            tx = comp.x;
            tz = comp.z;
            var span = Math.max(comp.width, comp.depth) * (comp.isBoard ? 1.45 : 2.1)
                       + (comp.isBoard ? 5.0 : 4.4);
            if (comp.isBoard) {
                dist = Math.max(span / (2 * tanV * aspect), span / (2 * tanV) * 1.35);
            } else {
                dist = Math.max(span / (2 * tanV * aspect), 8.5);
            }
            ty = comp.isBoard ? 0.4 : 0.35;
        } else if (wire) {
            tx = (wire.x1 + wire.x2) / 2;
            tz = (wire.z1 + wire.z2) / 2;
            var spanW = Math.max(Math.abs(wire.x2 - wire.x1), Math.abs(wire.z2 - wire.z1), 2.0);
            dist = Math.max((spanW * 1.6 + 5.0) / (2 * tanV * aspect), 9.5);
            ty = 0.5;
        }
        tx = M.clamp(tx, -22, 22);
        tz = M.clamp(tz, -15, 15);
        dist = M.clamp(dist, 8, 40);
        root.camViewName = "";
        root.animateCamera(root.camYaw, pitch, dist, tx, ty, tz);
    }

    // ------------------------------------------------------------------
    // State
    // ------------------------------------------------------------------
    property string camViewName: "perspective"
    property real camYaw: -20
    property real camPitch: 34
    property real camDist: 27
    property real camTx: 0.0
    property real camTy: 0.35
    property real camTz: 0.0
    property real fitRef: 27
    property bool smoothing: false
    property bool ready: false
    readonly property real fov: 40

    readonly property bool highQ: App.quality === "high"
    readonly property bool lowQ: App.quality === "low"
    readonly property bool reduceMotion: App.reduceMotion
    readonly property bool dark: Theme.dark
    readonly property bool touchLike: App.mobile || width < 600
    readonly property real pinPickRadius: root.touchLike ? 15.5 : 11.5
    readonly property color accent: Theme.colors.accent

    readonly property string tool: Editor.tool && Editor.tool.length > 0 ? Editor.tool : "select"
    readonly property string wireStartKey: Editor.wireStartKey ? String(Editor.wireStartKey) : ""
    readonly property var selectionInfo: Editor.selection
    readonly property bool hasSelection: !!(selectionInfo && selectionInfo.type)
    readonly property string selectedKind: hasSelection ? String(selectionInfo.type) : ""

    // Scene caches (pin world positions, component footprints, wire endpoints).
    property var compCache: []
    property var pinCache: []
    property var wireCache: []
    property int sceneRevision: 0

    // Hover state.
    property string hoverKind: "none"
    property string hoverPinKey: ""
    property string hoverCompId: ""
    property string hoverPinLabel: ""
    property string hoverPinKind: ""
    property string hoverPinPowerRole: ""
    property string hoverPinCompName: ""
    property real hoverX: 0
    property real hoverY: 0
    property bool hoverButtonHint: false

    // Pulse used by pin beacons and buzzer rings (one cheap animation).
    property real pulse: 0
    NumberAnimation on pulse {
        running: !root.reduceMotion
        loops: Animation.Infinite
        from: 0
        to: 1
        duration: 1500
    }

    // ------------------------------------------------------------------
    // Camera
    // ------------------------------------------------------------------
    function normalizeYaw(a) {
        var v = a;
        while (v > 180)
            v -= 360;
        while (v < -180)
            v += 360;
        return v;
    }

    function computeCamera() {
        var yawR = M.deg2rad(root.camYaw);
        var pitchR = M.deg2rad(root.camPitch);
        var horiz = root.camDist * Math.cos(pitchR);
        var camY = root.camTy + root.camDist * Math.sin(pitchR);
        var effPitch = root.camPitch;
        if (camY < 0.55) {
            camY = 0.55;
            effPitch = M.rad2deg(Math.atan2(camY - root.camTy, Math.max(horiz, 0.001)));
        }
        return {
            x: root.camTx + Math.sin(yawR) * horiz,
            y: camY,
            z: root.camTz + Math.cos(yawR) * horiz,
            pitch: effPitch,
            yaw: root.camYaw
        };
    }
    readonly property var camInfo: root.computeCamera()

    Timer {
        id: smoothTimer
        interval: 340
        onTriggered: root.smoothing = false
    }

    function animateCamera(yaw, pitch, dist, tx, ty, tz) {
        root.camPitch = M.clamp(pitch, -8, 89.5);
        root.camDist = M.clamp(dist, 8, 46);
        root.camTx = M.clamp(tx, -22, 22);
        root.camTy = M.clamp(ty, 0.05, 4.0);
        root.camTz = M.clamp(tz, -15, 15);
        var delta = ((yaw - root.camYaw + 540) % 360) - 180;
        var finalYaw = root.camYaw + delta;
        if (root.reduceMotion) {
            root.smoothing = false;
            smoothTimer.stop();
            root.camYaw = finalYaw;
        } else {
            root.smoothing = true;
            root.camYaw = finalYaw;
            smoothTimer.restart();
        }
    }

    function handleResize() {
        if (!root.ready) {
            if (root.width > 60 && root.height > 60) {
                root.ready = true;
                root.resetView();
            }
            return;
        }
        // Keep the default framing responsive while the window is resized,
        // unless the user has zoomed or chosen another preset.
        if (root.camViewName === "perspective" && Math.abs(root.camDist - root.fitRef) < 0.06) {
            root.smoothing = false;
            smoothTimer.stop();
            var fit = root.computeFitDist();
            var t = root.computeDefaultTarget();
            root.camDist = fit;
            root.camTx = t.x;
            root.camTz = t.z;
            root.fitRef = fit;
        }
    }
    onWidthChanged: root.handleResize()
    onHeightChanged: root.handleResize()

    // ------------------------------------------------------------------
    // Scene bounds and framing
    // ------------------------------------------------------------------
    function sceneBounds() {
        var comps = root.compCache;
        if (!comps || comps.length === 0)
            return { minX: -4.6, maxX: 4.6, minZ: -3.2, maxZ: 3.2 };
        var minX = 1e9, maxX = -1e9, minZ = 1e9, maxZ = -1e9;
        for (var i = 0; i < comps.length; ++i) {
            var c = comps[i];
            var rad = M.deg2rad(c.rotation);
            var hx = (Math.abs(c.width * Math.cos(rad)) + Math.abs(c.depth * Math.sin(rad))) * 0.5;
            var hz = (Math.abs(c.width * Math.sin(rad)) + Math.abs(c.depth * Math.cos(rad))) * 0.5;
            minX = Math.min(minX, c.x - hx);
            maxX = Math.max(maxX, c.x + hx);
            minZ = Math.min(minZ, c.z - hz);
            maxZ = Math.max(maxZ, c.z + hz);
        }
        return { minX: minX, maxX: maxX, minZ: minZ, maxZ: maxZ };
    }

    function computeDefaultTarget() {
        var b = root.sceneBounds();
        return {
            x: M.clamp((b.minX + b.maxX) * 0.5 - 0.28, -20, 20),
            y: 0.32,
            z: M.clamp((b.minZ + b.maxZ) * 0.5 + 0.3, -13, 13)
        };
    }

    function computeFitDist() {
        if (root.width < 10 || root.height < 10)
            return 27;
        var b = root.sceneBounds();
        var aspect = root.width / root.height;
        var tanV = Math.tan(M.deg2rad(root.fov * 0.5));
        var tanH = tanV * aspect;
        var ex = Math.max(2.0, b.maxX - b.minX);
        var ez = Math.max(2.0, b.maxZ - b.minZ);
        var pitch = M.deg2rad(root.defaultPitch());
        var halfW = root.touchLike ? ex * 0.5 * 1.03 + 0.12 : ex * 0.5 * 1.07 + 0.3;
        var halfH = (ez * 0.5 * Math.sin(pitch) + 1.7 * Math.cos(pitch)) * 0.86 + 0.4;
        return M.clamp(Math.max(halfW / tanH, halfH / tanV, 13.0), 8, 46);
    }

    function computeTopFitDist() {
        var b = root.sceneBounds();
        var aspect = root.width / root.height;
        var tanV = Math.tan(M.deg2rad(root.fov * 0.5));
        var tanH = tanV * aspect;
        var ex = Math.max(2.0, b.maxX - b.minX);
        var ez = Math.max(2.0, b.maxZ - b.minZ);
        var halfW = ex * 0.5 * 1.08 + 0.45;
        var halfH = ez * 0.5 * 1.08 + 0.45;
        return M.clamp(Math.max(halfW / tanH, halfH / tanV), 8, 46);
    }

    // ------------------------------------------------------------------
    // Scene cache
    // ------------------------------------------------------------------
    function rebuildScene() {
        var comps = [];
        var pins = [];
        var n = Editor.components.rowCount();
        for (var i = 0; i < n; ++i) {
            var idx = Editor.components.index(i, 0);
            var cid = String(Editor.components.data(idx, 0x0101));
            var partId = String(Editor.components.data(idx, 0x0102));
            var nameKey = String(Editor.components.data(idx, 0x0103));
            var kind = String(Editor.components.data(idx, 0x0104));
            var isBoard = Editor.components.data(idx, 0x0105) === true;
            var cx = Number(Editor.components.data(idx, 0x0106));
            var cz = Number(Editor.components.data(idx, 0x0107));
            var rot = Number(Editor.components.data(idx, 0x0108));
            var def = isBoard ? Library.board(partId) : Library.part(partId);
            var w = def && def.width !== undefined ? Number(def.width) : 1.6;
            var d = def && def.depth !== undefined ? Number(def.depth) : 1.2;
            var pinList = def && def.pins !== undefined ? def.pins : [];
            var rad = M.deg2rad(rot);
            var cs = Math.cos(rad);
            var sn = Math.sin(rad);
            var comp = {
                id: cid, partId: partId, nameKey: nameKey, kind: kind, isBoard: isBoard,
                x: cx, z: cz, rotation: rot, width: w, depth: d,
                height: isBoard ? 0.9 : M.partHeight(kind), pins: []
            };
            for (var j = 0; j < pinList.length; ++j) {
                var p = pinList[j];
                var rx = Number(p.x) * cs + Number(p.z) * sn;
                var rz = -Number(p.x) * sn + Number(p.z) * cs;
                var pin = {
                    compId: cid, pinId: String(p.id), label: String(p.label !== undefined ? p.label : p.id),
                    kind: String(p.kind !== undefined ? p.kind : ""),
                    powerRole: String(p.powerRole !== undefined ? p.powerRole : ""),
                    adcChannel: p.adcChannel !== undefined ? Number(p.adcChannel) : -1,
                    isBoard: isBoard, partId: partId, compNameKey: nameKey,
                    x: cx + rx, y: Number(p.y), z: cz + rz
                };
                comp.pins.push(pin);
                pins.push(pin);
            }
            comps.push(comp);
        }
        var wires = [];
        var wn = Editor.wires.rowCount();
        for (var k = 0; k < wn; ++k) {
            var wi = Editor.wires.index(k, 0);
            wires.push({
                id: String(Editor.wires.data(wi, 0x0101)),
                fromComponent: String(Editor.wires.data(wi, 0x0102)),
                fromPin: String(Editor.wires.data(wi, 0x0103)),
                toComponent: String(Editor.wires.data(wi, 0x0104)),
                toPin: String(Editor.wires.data(wi, 0x0105)),
                color: String(Editor.wires.data(wi, 0x0106) || "#ef4444"),
                soldered: Editor.wires.data(wi, 0x0107) === true,
                selected: Editor.wires.data(wi, 0x0108) === true,
                x1: Number(Editor.wires.data(wi, 0x0109)),
                y1: Number(Editor.wires.data(wi, 0x010a)),
                z1: Number(Editor.wires.data(wi, 0x010b)),
                x2: Number(Editor.wires.data(wi, 0x010c)),
                y2: Number(Editor.wires.data(wi, 0x010d)),
                z2: Number(Editor.wires.data(wi, 0x010e)),
                fromPinLabel: String(Editor.wires.data(wi, 0x010f) || ""),
                toPinLabel: String(Editor.wires.data(wi, 0x0110) || ""),
                fromNameKey: String(Editor.wires.data(wi, 0x0113) || ""),
                toNameKey: String(Editor.wires.data(wi, 0x0114) || "")
            });
        }
        root.compCache = comps;
        root.pinCache = pins;
        root.wireCache = wires;
        root.sceneRevision++;
    }

    function compById(id) {
        var list = root.compCache;
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === id)
                return list[i];
        }
        return null;
    }

    function wireById(id) {
        var list = root.wireCache;
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === id)
                return list[i];
        }
        return null;
    }

    function pinByKey(key) {
        var parts = String(key).split("|");
        if (parts.length < 2)
            return null;
        var list = root.pinCache;
        for (var i = 0; i < list.length; ++i) {
            if (list[i].compId === parts[0] && list[i].pinId === parts[1])
                return list[i];
        }
        return null;
    }

    // ------------------------------------------------------------------
    // Picking
    // ------------------------------------------------------------------
    function parsePinName(name) {
        var parts = String(name).split(":");
        if (parts.length >= 3 && parts[0] === "pin")
            return { compId: parts[1], pinId: parts[2] };
        return null;
    }

    function nearestPin(mx, my) {
        var pins = root.pinCache;
        if (!pins || pins.length === 0)
            return null;
        var best = null;
        var bestD = root.pinPickRadius;
        for (var i = 0; i < pins.length; ++i) {
            var p = pins[i];
            var vp = camera.mapToViewport(Qt.vector3d(p.x, p.y, p.z));
            if (vp.z <= 0)
                continue;
            var px = vp.x * root.width;
            var py = vp.y * root.height;
            if (px < -24 || px > root.width + 24 || py < -24 || py > root.height + 24)
                continue;
            var d = Math.hypot(px - mx, py - my);
            if (d < bestD) {
                bestD = d;
                best = {
                    compId: p.compId, pinId: p.pinId, pin: p,
                    screenDist: d, camDist: vp.z + camera.clipNear
                };
            }
        }
        return best;
    }

    function nearestWire(mx, my) {
        var count = wireRepeater.count;
        if (count <= 0)
            return null;
        var best = null;
        var baseTol = root.touchLike ? 9.0 : 4.5;
        var tanHalf = Math.tan(M.deg2rad(root.fov * 0.5));
        for (var i = 0; i < count; ++i) {
            var obj = wireRepeater.objectAt(i);
            if (!obj || !obj.wireItem)
                continue;
            var w = obj.wireItem;
            if (!w.curvePoint)
                continue;
            var steps = 20;
            var prevX = 0, prevY = 0, prevCam = 0, hasPrev = false;
            var bestLocal = 1e9;
            var bestCam = 0;
            for (var s = 0; s <= steps; ++s) {
                var p = w.curvePoint(s / steps);
                var vp = camera.mapToViewport(Qt.vector3d(p.x, p.y, p.z));
                if (vp.z <= 0) {
                    hasPrev = false;
                    continue;
                }
                var sx = vp.x * root.width;
                var sy = vp.y * root.height;
                var curCam = vp.z + camera.clipNear;
                if (hasPrev) {
                    var dx = sx - prevX;
                    var dy = sy - prevY;
                    var l2 = dx * dx + dy * dy;
                    var t = l2 > 1e-6 ? ((mx - prevX) * dx + (my - prevY) * dy) / l2 : 0;
                    t = Math.max(0, Math.min(1, t));
                    var qx = prevX + t * dx;
                    var qy = prevY + t * dy;
                    var dd = Math.hypot(qx - mx, qy - my);
                    if (dd < bestLocal) {
                        bestLocal = dd;
                        bestCam = prevCam + t * (curCam - prevCam);
                    }
                }
                prevX = sx;
                prevY = sy;
                prevCam = curCam;
                hasPrev = true;
            }
            if (bestLocal > 1e8)
                continue;
            var pxPerCm = root.height / (2 * Math.max(bestCam, 0.5) * tanHalf);
            var tol = baseTol + M.WIRE_RADIUS * pxPerCm * 1.5;
            if (bestLocal <= tol && (!best || bestLocal < best.distPx)) {
                best = {
                    wireId: w.wireId, wireIndex: i, distPx: bestLocal,
                    camDist: bestCam, tol: tol
                };
            }
        }
        return best;
    }

    // Resolve what is under the cursor. Pins win over bodies and wires; wires
    // win over bodies when they pass in front of them.
    function resolvePick(mx, my) {
        var pin = root.nearestPin(mx, my);
        var wire = root.nearestWire(mx, my);
        var hits = view3d.pickAll(mx, my);
        var solid = null;
        for (var i = 0; i < hits.length; ++i) {
            var h = hits[i];
            var o = h.objectHit;
            if (!o)
                continue;
            var n = o.objectName ? String(o.objectName) : "";
            if (n.indexOf("pin:") !== 0 && n.indexOf("comp:") !== 0)
                continue;
            if (!solid || h.distance < solid.dist)
                solid = { name: n, dist: h.distance };
        }
        if (pin) {
            var accepted = false;
            if (!solid)
                accepted = true;
            else if (solid.name === "pin:" + pin.compId + ":" + pin.pinId)
                accepted = true;
            else if (solid.name === "comp:" + pin.compId) {
                // A pin belongs to its own body/proxy, which can legitimately be
                // closer to the camera (e.g. looking straight down). Accept the
                // pin when it is not behind the body or when the cursor is right
                // on the pin.
                accepted = pin.camDist <= solid.dist + 0.65
                           || pin.screenDist <= (root.touchLike ? 8.0 : 5.0);
            }
            else if (solid.name.indexOf("pin:") === 0)
                accepted = pin.camDist <= solid.dist + 0.85;
            else
                accepted = pin.camDist <= solid.dist + 0.45;
            if (accepted)
                return { kind: "pin", compId: pin.compId, pinId: pin.pinId, camDist: pin.camDist };
            if (solid && solid.name.indexOf("pin:") === 0) {
                var occl = root.parsePinName(solid.name);
                if (occl)
                    return { kind: "pin", compId: occl.compId, pinId: occl.pinId, camDist: solid.dist };
            }
        }
        if (solid && solid.name.indexOf("pin:") === 0) {
            var direct = root.parsePinName(solid.name);
            if (direct)
                return { kind: "pin", compId: direct.compId, pinId: direct.pinId, camDist: solid.dist };
        }
        // Selection prefers components over wires that cross them (wires are
        // thin and easy to hit elsewhere); the solder and erase tools prefer the
        // wire when the cursor is on it, since that is what those tools act on.
        var solidComp = (solid && solid.name.indexOf("comp:") === 0)
                        ? { kind: "comp", compId: solid.name.substring(5), camDist: solid.dist } : null;
        var wireHit = (wire && (!solid || wire.camDist <= solid.dist + 0.35))
                      ? { kind: "wire", wireId: wire.wireId, camDist: wire.camDist } : null;
        if ((root.tool === "solder" || root.tool === "erase") && wireHit)
            return wireHit;
        if (solidComp)
            return solidComp;
        if (wireHit)
            return wireHit;
        if (wire)
            return { kind: "wire", wireId: wire.wireId, camDist: wire.camDist };
        return { kind: "none" };
    }

    // Screen-space box of a component's footprint, used for the button hint.
    function compScreenBox(comp, y) {
        var rad = M.deg2rad(comp.rotation);
        var cs = Math.cos(rad);
        var sn = Math.sin(rad);
        var hw = comp.width * 0.5 + 0.12;
        var hd = comp.depth * 0.5 + 0.12;
        var corners = [[-hw, -hd], [hw, -hd], [hw, hd], [-hw, hd]];
        var minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        for (var i = 0; i < corners.length; ++i) {
            var lx = corners[i][0];
            var lz = corners[i][1];
            var wx = comp.x + lx * cs + lz * sn;
            var wz = comp.z - lx * sn + lz * cs;
            var vp = camera.mapToViewport(Qt.vector3d(wx, y, wz));
            if (vp.z <= 0)
                return null;
            var px = vp.x * root.width;
            var py = vp.y * root.height;
            minX = Math.min(minX, px);
            maxX = Math.max(maxX, px);
            minY = Math.min(minY, py);
            maxY = Math.max(maxY, py);
        }
        return { minX: minX, minY: minY, maxX: maxX, maxY: maxY };
    }

    function buttonUnderCursor(mx, my) {
        var comps = root.compCache;
        for (var i = 0; i < comps.length; ++i) {
            var c = comps[i];
            if (c.kind !== "button")
                continue;
            var box = root.compScreenBox(c, 0.3);
            if (!box)
                continue;
            if (mx >= box.minX - 6 && mx <= box.maxX + 6 && my >= box.minY - 6 && my <= box.maxY + 6)
                return c;
        }
        return null;
    }

    // ------------------------------------------------------------------
    // Hover
    // ------------------------------------------------------------------
    function clearHover() {
        if (root.hoverKind !== "none") {
            root.hoverKind = "none";
            root.hoverPinKey = "";
            root.hoverCompId = "";
            root.hoverButtonHint = false;
        }
    }

    function updateHover(mx, my) {
        if (!root.ready)
            return;
        if (pointer.press !== null || pointer.dragging || pointer.orbitActive || pointer.panActive) {
            root.clearHover();
            return;
        }
        root.hoverX = mx;
        root.hoverY = my;
        var pin = root.nearestPin(mx, my);
        if (pin) {
            var key = pin.compId + "|" + pin.pinId;
            if (root.hoverPinKey === key && root.hoverKind === "pin")
                return;
            var meta = Editor.pinMeta(pin.compId, pin.pinId) || {};
            var nk = meta.componentNameKey !== undefined ? String(meta.componentNameKey) : "";
            root.hoverKind = "pin";
            root.hoverPinKey = key;
            root.hoverCompId = "";
            root.hoverButtonHint = false;
            root.hoverPinLabel = meta.label !== undefined ? String(meta.label) : pin.pin.label;
            root.hoverPinKind = meta.pinKind !== undefined ? String(meta.pinKind) : pin.pin.kind;
            root.hoverPinPowerRole = meta.powerRole !== undefined ? String(meta.powerRole) : pin.pin.powerRole;
            root.hoverPinCompName = nk.length > 0 ? qsTr(nk) : M.fallbackName(meta.partId || pin.pin.partId);
            return;
        }
        if (root.tool === "select") {
            var btn = root.buttonUnderCursor(mx, my);
            if (btn) {
                if (root.hoverKind === "comp" && root.hoverCompId === btn.id && root.hoverButtonHint)
                    return;
                var bnk = btn.nameKey && btn.nameKey.length > 0 ? btn.nameKey : "";
                root.hoverKind = "comp";
                root.hoverPinKey = "";
                root.hoverCompId = btn.id;
                root.hoverButtonHint = true;
                root.hoverPinCompName = bnk.length > 0 ? qsTr(bnk) : M.fallbackName(btn.partId);
                return;
            }
        }
        root.clearHover();
    }

    function pinKindText() {
        if (root.hoverPinKind === "power")
            return qsTr("inspector.hint.power");
        if (root.hoverPinKind === "analog")
            return qsTr("inspector.hint.analog");
        if (root.hoverPinKind === "special")
            return qsTr("inspector.hint.special");
        if (root.hoverPinKind === "gpio")
            return qsTr("inspector.hint.gpio");
        return "";
    }

    function pinKindTone() {
        if (root.hoverPinKind === "power")
            return root.hoverPinPowerRole === "gnd" ? Theme.colors.textSecondary : Theme.colors.warning;
        if (root.hoverPinKind === "analog")
            return Theme.colors.success;
        if (root.hoverPinKind === "special")
            return Theme.colors.textSecondary;
        return Theme.colors.accent;
    }

    // ------------------------------------------------------------------
    // Camera drag helpers
    // ------------------------------------------------------------------
    function panByPixels(dx, dy) {
        root.smoothing = false;
        smoothTimer.stop();
        var k = 2 * root.camDist * Math.tan(M.deg2rad(root.fov * 0.5)) / Math.max(root.height, 1);
        var yawR = M.deg2rad(root.camYaw);
        var pitchR = M.deg2rad(root.camInfo.pitch);
        var rx = Math.cos(yawR);
        var rz = -Math.sin(yawR);
        var ux = -Math.sin(yawR) * Math.sin(pitchR);
        var uy = Math.cos(pitchR);
        var uz = -Math.cos(yawR) * Math.sin(pitchR);
        root.camTx = M.clamp(root.camTx - rx * dx * k + ux * dy * k, -22, 22);
        root.camTz = M.clamp(root.camTz - rz * dx * k + uz * dy * k, -15, 15);
        root.camTy = M.clamp(root.camTy + uy * dy * k, 0.05, 4.0);
        root.camViewName = "";
    }

    function rayToDesk(mx, my) {
        var nx = mx / Math.max(root.width, 1);
        var ny = my / Math.max(root.height, 1);
        var p0 = camera.mapFromViewport(Qt.vector3d(nx, ny, 0));
        var p1 = camera.mapFromViewport(Qt.vector3d(nx, ny, 1));
        var dir = p1.minus(p0);
        if (Math.abs(dir.y) < 1e-6)
            return null;
        var t = (0 - p0.y) / dir.y;
        if (t < 0 || !isFinite(t))
            return null;
        return Qt.vector3d(p0.x + dir.x * t, 0, p0.z + dir.z * t);
    }

    // ------------------------------------------------------------------
    // Pointer state machine
    // ------------------------------------------------------------------
    QtObject {
        id: pointer
        property var press: null
        property bool dragging: false
        property string dragMode: ""
        property bool pendingClear: false
        property bool wasDragged: false
        property real lastX: 0
        property real lastY: 0
        property real grabOffX: 0
        property real grabOffZ: 0
        property bool orbitActive: false
        property bool panActive: false
    }

    function beginPress(x, y) {
        if (pointer.press !== null || !root.ready)
            return;
        root.clearHover();
        var hit = root.resolvePick(x, y);
        var press = {
            kind: hit.kind,
            compId: hit.compId || "",
            pinId: hit.pinId || "",
            wireId: hit.wireId || "",
            startX: x, startY: y,
            held: false, moving: false
        };
        pointer.press = press;
        pointer.wasDragged = false;
        pointer.pendingClear = false;
        if (root.tool === "select") {
            if (hit.kind === "pin" || hit.kind === "comp") {
                var cid = hit.compId;
                var comp = root.compById(cid);
                Editor.selectObject("component", cid);
                if (comp && comp.kind === "button") {
                    Editor.setButtonPressed(cid, true);
                    press.held = true;
                } else {
                    Editor.beginMove(cid);
                    press.moving = true;
                    var p = root.rayToDesk(x, y);
                    if (p && comp) {
                        pointer.grabOffX = p.x - comp.x;
                        pointer.grabOffZ = p.z - comp.z;
                    } else {
                        pointer.grabOffX = 0;
                        pointer.grabOffZ = 0;
                    }
                }
            } else if (hit.kind === "wire") {
                Editor.selectObject("wire", hit.wireId);
            }
        }
    }

    function pressReleased() {
        var press = pointer.press;
        if (!press)
            return;
        if (!pointer.dragging) {
            if (press.held) {
                Editor.setButtonPressed(press.compId, false);
                press.held = false;
            }
            if (press.moving) {
                Editor.endMove();
                press.moving = false;
            }
        }
        if (!pointer.dragging && !pointer.wasDragged) {
            pointer.pendingClear = true;
            Qt.callLater(root.expirePress);
        }
    }

    function expirePress() {
        if (pointer.dragging || pointer.wasDragged)
            return;
        if (pointer.pendingClear) {
            if (pointer.press) {
                if (pointer.press.held)
                    Editor.setButtonPressed(pointer.press.compId, false);
                if (pointer.press.moving)
                    Editor.endMove();
            }
            pointer.press = null;
            pointer.pendingClear = false;
        }
    }

    function handleTap() {
        var press = pointer.press;
        if (pointer.dragging || pointer.wasDragged) {
            pointer.pendingClear = false;
            return;
        }
        pointer.pendingClear = false;
        if (!press) {
            pointer.press = null;
            return;
        }
        // `tapped` can arrive before the handler's pressed state flips to false,
        // so release any held button / pending move here as well.
        if (press.held) {
            Editor.setButtonPressed(press.compId, false);
            press.held = false;
        }
        if (press.moving) {
            Editor.endMove();
            press.moving = false;
        }
        var tool = root.tool;
        if (tool === "select") {
            if (press.kind !== "comp" && press.kind !== "pin" && press.kind !== "wire")
                Editor.clearSelection();
        } else if (tool === "wire") {
            if (press.kind === "pin")
                Editor.toggleWirePin(press.compId, press.pinId);
            else if (press.kind === "none")
                Editor.cancelWire();
        } else if (tool === "solder") {
            if (press.kind === "pin")
                Editor.solderAtPin(press.compId, press.pinId);
            else if (press.kind === "wire")
                Editor.toggleSolder(press.wireId);
        } else if (tool === "erase") {
            if (press.kind === "wire")
                Editor.eraseObject("wire", press.wireId);
            else if (press.kind === "comp" || press.kind === "pin")
                Editor.eraseObject("component", press.compId);
        }
        pointer.press = null;
        root.clearHover();
    }

    function beginDrag(x, y) {
        pointer.dragging = true;
        pointer.wasDragged = true;
        pointer.pendingClear = false;
        root.clearHover();
        if (!pointer.press) {
            var hit = root.resolvePick(x, y);
            pointer.press = {
                kind: hit.kind,
                compId: hit.compId || "",
                pinId: hit.pinId || "",
                wireId: hit.wireId || "",
                startX: x, startY: y,
                held: false, moving: false
            };
        }
        var press = pointer.press;
        pointer.lastX = x;
        pointer.lastY = y;
        if (root.tool === "select" && (press.kind === "comp" || press.kind === "pin")) {
            var cid = press.compId;
            var comp = root.compById(cid);
            if (!comp) {
                pointer.dragMode = "none";
                return;
            }
            if (press.held) {
                Editor.setButtonPressed(cid, false);
                press.held = false;
            }
            if (!press.moving) {
                Editor.beginMove(cid);
                press.moving = true;
                var p = root.rayToDesk(press.startX, press.startY);
                if (p) {
                    pointer.grabOffX = p.x - comp.x;
                    pointer.grabOffZ = p.z - comp.z;
                } else {
                    pointer.grabOffX = 0;
                    pointer.grabOffZ = 0;
                }
            }
            pointer.dragMode = "move";
            root.dragMove(x, y);
        } else if (press.kind === "none") {
            pointer.dragMode = "orbit";
        } else {
            // Drag started on an object in a tool that does not drag objects:
            // keep the camera still, as the gesture belongs to the object.
            pointer.dragMode = "none";
        }
    }

    function dragMove(x, y) {
        var dx = x - pointer.lastX;
        var dy = y - pointer.lastY;
        pointer.lastX = x;
        pointer.lastY = y;
        if (pointer.dragMode === "move") {
            if (!pointer.press || !pointer.press.moving)
                return;
            var p = root.rayToDesk(x, y);
            if (!p)
                return;
            var nx = p.x - pointer.grabOffX;
            var nz = p.z - pointer.grabOffZ;
            if (App.snapToGrid) {
                nx = Math.round(nx / 0.25) * 0.25;
                nz = Math.round(nz / 0.25) * 0.25;
            }
            Editor.moveComponent(pointer.press.compId, nx, nz);
        } else if (pointer.dragMode === "orbit") {
            root.orbitBy(-dx * 0.28, dy * 0.2);
        }
    }

    function endDrag(x, y) {
        pointer.lastX = x;
        pointer.lastY = y;
        var press = pointer.press;
        if (press) {
            if (press.held)
                Editor.setButtonPressed(press.compId, false);
            if (press.moving)
                Editor.endMove();
        }
        pointer.dragging = false;
        pointer.dragMode = "";
        pointer.press = null;
        pointer.pendingClear = false;
        pointer.wasDragged = false;
    }

    function beginOrbit(x, y) {
        pointer.orbitActive = true;
        pointer.lastX = x;
        pointer.lastY = y;
        root.clearHover();
    }

    function dragOrbit(x, y) {
        if (!pointer.orbitActive)
            return;
        var dx = x - pointer.lastX;
        var dy = y - pointer.lastY;
        pointer.lastX = x;
        pointer.lastY = y;
        root.orbitBy(-dx * 0.28, dy * 0.2);
    }

    function endOrbit() {
        pointer.orbitActive = false;
    }

    function beginPan(x, y) {
        pointer.panActive = true;
        pointer.lastX = x;
        pointer.lastY = y;
        root.clearHover();
    }

    function dragPan(x, y) {
        if (!pointer.panActive)
            return;
        var dx = x - pointer.lastX;
        var dy = y - pointer.lastY;
        pointer.lastX = x;
        pointer.lastY = y;
        root.panByPixels(dx, dy);
    }

    function endPan() {
        pointer.panActive = false;
    }

    function cancelInteraction() {
        if (pointer.press) {
            if (pointer.press.held)
                Editor.setButtonPressed(pointer.press.compId, false);
            if (pointer.press.moving)
                Editor.endMove();
        }
        pointer.press = null;
        pointer.dragging = false;
        pointer.dragMode = "";
        pointer.pendingClear = false;
        pointer.wasDragged = false;
        pointer.orbitActive = false;
        pointer.panActive = false;
    }

    // ------------------------------------------------------------------
    // Selected component label
    // ------------------------------------------------------------------
    function computeSelectedLabel() {
        var sel = root.selectionInfo;
        if (!sel || sel.type !== "component" || !sel.id)
            return null;
        if (pointer.dragMode === "move")
            return null;
        // Reading the camera state makes this binding re-evaluate on camera moves.
        var camKey = root.camTx + root.camTy + root.camTz + root.camYaw + root.camPitch + root.camDist;
        var c = root.compById(String(sel.id));
        if (!c)
            return null;
        var yTop = c.isBoard ? 0.62 : Math.min(c.height + 0.35, 2.0);
        var zTop = c.isBoard ? c.z - c.depth * 0.36 : c.z;
        var vp = camera.mapToViewport(Qt.vector3d(c.x, yTop, zTop));
        if (vp.z <= 0 || vp.x < 0.03 || vp.x > 0.97 || vp.y < 0.04 || vp.y > 0.94)
            return null;
        var nk = c.nameKey && c.nameKey.length > 0 ? c.nameKey : "";
        return {
            x: vp.x * root.width,
            y: vp.y * root.height,
            text: nk.length > 0 ? qsTr(nk) : M.fallbackName(c.partId),
            camKey: camKey
        };
    }
    readonly property var selectedLabel: root.computeSelectedLabel()

    // ------------------------------------------------------------------
    // Model / project lifecycle
    // ------------------------------------------------------------------
    Connections {
        target: Editor
        function onCircuitChanged() { root.rebuildScene(); }
        function onProjectLoaded() {
            root.rebuildScene();
            root.clearHover();
            root.resetView();
        }
        function onProjectChanged() { root.rebuildScene(); }
        function onToolChanged() {
            root.clearHover();
            pointer.press = null;
            pointer.dragging = false;
            pointer.dragMode = "";
            pointer.orbitActive = false;
            pointer.panActive = false;
        }
    }

    Component.onCompleted: {
        root.rebuildScene();
        if (root.width > 60 && root.height > 60) {
            root.ready = true;
            root.resetView();
        }
    }

    // ==================================================================
    // 3D scene
    // ==================================================================
    View3D {
        id: view3d
        anchors.fill: parent
        camera: camera
        renderMode: View3D.Offscreen
        environment: ExtendedSceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: Theme.colors.canvas
            tonemapMode: SceneEnvironment.TonemapModeFilmic
            exposure: 1.0
            lightProbe: Texture {
                textureData: ProceduralSkyTextureData {
                    skyTopColor: root.dark ? "#182338" : "#c9d4e4"
                    skyHorizonColor: root.dark ? "#2b3a52" : "#e6edf6"
                    skyCurve: 0.65
                    skyEnergy: root.dark ? 0.55 : 0.7
                    groundHorizonColor: root.dark ? "#121a27" : "#b4c0d2"
                    groundBottomColor: root.dark ? "#05080d" : "#8492a8"
                    groundCurve: 0.5
                    groundEnergy: root.dark ? 0.26 : 0.38
                }
            }
            probeExposure: root.dark ? 0.42 : 0.3
            antialiasingMode: root.lowQ || (App.mobile && !root.highQ) ? SceneEnvironment.NoAA : SceneEnvironment.SSAA
            antialiasingQuality: root.highQ ? SceneEnvironment.High : SceneEnvironment.Medium
            fxaaEnabled: root.lowQ || (App.mobile && !root.highQ)
            specularAAEnabled: root.highQ
            aoEnabled: root.highQ
            aoStrength: 70
            aoDistance: 2.0
            aoSoftness: 38
            aoSampleRate: 3
            aoBias: 0.02
            aoDither: true
            glowEnabled: !root.lowQ
            glowStrength: root.dark ? 0.72 : 0.5
            glowIntensity: root.dark ? 0.4 : 0.24
            glowBloom: 0.1
            glowBlendMode: ExtendedSceneEnvironment.Screen
            glowLevel: ExtendedSceneEnvironment.One | ExtendedSceneEnvironment.Two
            glowHDRMinimumValue: 1.25
            glowHDRMaximumValue: 8.0
            glowHDRScale: 1.35
            glowQualityHigh: false
            vignetteEnabled: false
        }

        PerspectiveCamera {
            id: camera
            position: Qt.vector3d(root.camInfo.x, root.camInfo.y, root.camInfo.z)
            eulerRotation: Qt.vector3d(-root.camInfo.pitch, root.camInfo.yaw, 0)
            fieldOfView: root.fov
            clipNear: 0.5
            clipFar: 200
        }

        // ---- Lights --------------------------------------------------------
        // Directional lights emit along their local -Z axis, so a negative X
        // rotation tilts the beam down and Y steers the azimuth.
        DirectionalLight {
            color: root.dark ? "#fff0da" : "#fff6ea"
            brightness: root.dark ? 1.12 : 0.72
            ambientColor: root.dark ? "#101725" : "#232b3a"
            eulerRotation: Qt.vector3d(-42, -34, 0)
            castsShadow: false
        }
        DirectionalLight {
            color: "#a9c9ff"
            brightness: root.dark ? 0.3 : 0.16
            ambientColor: "#080d16"
            eulerRotation: Qt.vector3d(-24, 55, 0)
            castsShadow: false
        }
        DirectionalLight {
            color: M.mixColors(Theme.colors.accent, "#ffffff", 0.42)
            brightness: root.dark ? 0.86 : 0.28
            ambientColor: "#000000"
            eulerRotation: Qt.vector3d(-20, 144, 0)
            castsShadow: false
        }
        // Warm pool of light above the desk.
        PointLight {
            position: Qt.vector3d(root.camTx * 0.5, 9.5, root.camTz * 0.5 + 0.8)
            color: root.dark ? "#ffe7c6" : "#fff2df"
            brightness: root.dark ? 3.6 : 1.2
            constantFade: 0.6
            linearFade: 0.22
            quadraticFade: 0.1
            castsShadow: false
        }

        // ---- Desk ----------------------------------------------------------
        // A large table surface sits under the 44 x 28 cm workbench mat so the
        // mat edge fades into a lit desk rather than into empty background.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, -0.2, 0)
            scale: M.cube(110.0, 0.4, 80.0)
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                baseColor: M.darken(Theme.colors.deskEdge, root.dark ? 0.4 : 0.06)
                roughness: 0.66
                metalness: 0.04
                specularAmount: 0.34
            }
        }
        // The workbench mat itself, with a subtle grid texture.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, -0.09, 0)
            scale: M.cube(44.0, 0.18, 28.0)
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                baseColor: M.darken(Theme.colors.deskEdge, root.dark ? 0.18 : 0.02)
                roughness: 0.62
                metalness: 0.05
                specularAmount: 0.4
            }
        }
        Model {
            source: "#Rectangle"
            position: Qt.vector3d(0, 0.002, 0)
            eulerRotation: Qt.vector3d(-90, 0, 0)
            scale: M.plane(44.0, 28.0)
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                baseColorMap: App.showGrid ? deskTexture : null
                baseColor: App.showGrid
                            ? (root.dark ? "#6d788c" : "#9ca8bc")
                            : (root.dark ? "#8c9ab4" : "#d5dce8")
                roughness: 0.74
                metalness: 0.02
                specularAmount: 0.3
            }
        }

        // ---- Scene content -------------------------------------------------
        Node {
            id: sceneRoot

            Repeater3D {
                id: compRepeater
                model: Editor.components
                delegate: Node {
                    id: compDelegate
                    required property string id
                    required property string nameKey
                    required property string partId
                    required property string kind
                    required property bool isBoard
                    required property real x
                    required property real z
                    required property real rotation
                    required property bool selected
                    required property var props
                    readonly property var simState: {
                        var ds = Sim.deviceStates;
                        return (ds && ds[compDelegate.id] !== undefined) ? ds[compDelegate.id] : ({});
                    }
                    readonly property bool buttonPressed: !!(Editor.pressedButtons
                                                               && Editor.pressedButtons[compDelegate.id])

                    Loader3D {
                        sourceComponent: compDelegate.isBoard ? boardComp : partComp
                    }
                    Component {
                        id: boardComp
                        Board3D {
                            componentId: compDelegate.id
                            boardId: compDelegate.partId
                            posX: compDelegate.x
                            posZ: compDelegate.z
                            yaw: compDelegate.rotation
                            selected: compDelegate.selected
                            onboardLedOn: Sim.onboardLedOn === true
                            hoverPinKey: root.hoverPinKey
                            startKey: root.wireStartKey
                            pulse: root.pulse
                            highQuality: root.highQ
                        }
                    }
                    Component {
                        id: partComp
                        Part3D {
                            componentId: compDelegate.id
                            partId: compDelegate.partId
                            kind: compDelegate.kind
                            posX: compDelegate.x
                            posZ: compDelegate.z
                            yaw: compDelegate.rotation
                            selected: compDelegate.selected
                            props: compDelegate.props
                            state: compDelegate.simState
                            pressed: compDelegate.buttonPressed
                            reduceMotion: root.reduceMotion
                            pulse: root.pulse
                            hoverPinKey: root.hoverPinKey
                            startKey: root.wireStartKey
                            accent: Theme.colors.accent
                        }
                    }
                }
            }

            Repeater3D {
                id: wireRepeater
                model: Editor.wires
                delegate: Node {
                    id: wireDelegate
                    required property string id
                    required property string fromComponent
                    required property string fromPin
                    required property string toComponent
                    required property string toPin
                    required property string color
                    required property bool soldered
                    required property bool selected
                    required property real x1
                    required property real y1
                    required property real z1
                    required property real x2
                    required property real y2
                    required property real z2
                    property alias wireItem: wireNode
                    Wire3D {
                        id: wireNode
                        wireId: wireDelegate.id
                        x1: wireDelegate.x1
                        y1: wireDelegate.y1
                        z1: wireDelegate.z1
                        x2: wireDelegate.x2
                        y2: wireDelegate.y2
                        z2: wireDelegate.z2
                        color: wireDelegate.color
                        soldered: wireDelegate.soldered
                        selected: wireDelegate.selected
                        fromComponent: wireDelegate.fromComponent
                        fromPin: wireDelegate.fromPin
                        toComponent: wireDelegate.toComponent
                        toPin: wireDelegate.toPin
                        reduceMotion: root.reduceMotion
                        highQuality: root.highQ
                    }
                }
            }
        }

        Texture {
            id: deskTexture
            source: Theme.dark ? "qrc:/resources/textures/desk-dark.png"
                               : "qrc:/resources/textures/desk-light.png"
            generateMipmaps: true
            minFilter: Texture.Linear
            mipFilter: Texture.Linear
            magFilter: Texture.Linear
        }
    }

    // ==================================================================
    // Overlays
    // ==================================================================

    // Screen-space vignette; keeps the attention on the lit desk area.
    Canvas {
        id: vignette
        anchors.fill: parent
        enabled: false
        z: 1
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            var w = width;
            var h = height;
            if (w < 2 || h < 2)
                return;
            var cx = w * 0.5;
            var cy = h * 0.47;
            var r = Math.sqrt(w * w + h * h) * 0.54;
            var g = ctx.createRadialGradient(cx, cy, r * 0.34, cx, cy, r);
            if (root.dark) {
                g.addColorStop(0, "rgba(3,7,15,0)");
                g.addColorStop(0.58, "rgba(3,7,15,0.16)");
                g.addColorStop(1, "rgba(2,4,9,0.8)");
            } else {
                g.addColorStop(0, "rgba(22,32,52,0)");
                g.addColorStop(0.6, "rgba(22,32,52,0.08)");
                g.addColorStop(1, "rgba(22,32,52,0.4)");
            }
            ctx.fillStyle = g;
            ctx.fillRect(0, 0, w, h);
        }
        Connections {
            target: root
            function onWidthChanged() { vignette.requestPaint(); }
            function onHeightChanged() { vignette.requestPaint(); }
        }
        Connections {
            target: Theme
            function onChanged() { vignette.requestPaint(); }
        }
        Component.onCompleted: requestPaint()
    }

    // Pin tooltip.
    Rectangle {
        id: pinTip
        visible: root.hoverKind === "pin"
        opacity: visible ? 1 : 0
        enabled: false
        z: 40
        width: tipBody.implicitWidth + 22
        height: tipBody.implicitHeight + 14
        radius: 11
        color: Theme.colors.glass
        border.width: 1
        border.color: Theme.colors.border
        Behavior on opacity { NumberAnimation { duration: 90 } }
        x: {
            var want = root.hoverX + 18;
            if (want + width > root.width - 8)
                want = root.hoverX - width - 14;
            return Math.max(8, Math.min(root.width - width - 8, want));
        }
        y: root.hoverY + 20 + height > root.height - 8
           ? Math.max(8, root.hoverY - height - 12)
           : root.hoverY + 20

        Row {
            id: tipBody
            anchors.centerIn: parent
            spacing: 8
            Rectangle {
                width: 8
                height: 8
                radius: 4
                anchors.verticalCenter: parent.verticalCenter
                color: root.pinKindTone()
            }
            Column {
                spacing: 2
                Row {
                    spacing: 7
                    Text {
                        text: root.hoverPinLabel
                        color: Theme.colors.text
                        font.family: Theme.fontMono
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Rectangle {
                        visible: root.pinKindText().length > 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: kindLabel.implicitWidth + 12
                        height: 17
                        radius: 6
                        color: M.withAlpha(root.pinKindTone(), 0.16)
                        border.width: 1
                        border.color: M.withAlpha(root.pinKindTone(), 0.34)
                        Text {
                            id: kindLabel
                            anchors.centerIn: parent
                            text: root.pinKindText()
                            color: root.pinKindTone()
                            font.family: Theme.fontText
                            font.pixelSize: 9
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.6
                        }
                    }
                }
                Text {
                    text: root.hoverPinCompName
                    color: Theme.colors.textSecondary
                    font.family: Theme.fontText
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, 230)
                }
            }
        }
    }

    // Button hint ("Hold to press").
    Rectangle {
        id: buttonHint
        visible: root.hoverButtonHint && root.hoverKind === "comp" && root.tool === "select"
        opacity: visible ? 1 : 0
        enabled: false
        z: 40
        width: hintRow.implicitWidth + 20
        height: hintRow.implicitHeight + 12
        radius: 10
        color: Theme.colors.glass
        border.width: 1
        border.color: Theme.colors.border
        Behavior on opacity { NumberAnimation { duration: 90 } }
        x: {
            var want = root.hoverX + 18;
            if (want + width > root.width - 8)
                want = root.hoverX - width - 14;
            return Math.max(8, Math.min(root.width - width - 8, want));
        }
        y: root.hoverY + 20 + height > root.height - 8
           ? Math.max(8, root.hoverY - height - 12)
           : root.hoverY + 20
        Row {
            id: hintRow
            anchors.centerIn: parent
            spacing: 7
            Rectangle {
                width: 7
                height: 7
                radius: 3.5
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.colors.accent
            }
            Text {
                text: qsTr("help.mouse.press")
                color: Theme.colors.text
                font.family: Theme.fontText
                font.pixelSize: 11
                font.weight: Font.Medium
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    // Floating name tag for the selected component.
    Rectangle {
        id: selTag
        visible: root.selectedLabel !== null && !root.touchLike
        opacity: visible ? 1 : 0
        enabled: false
        z: 38
        width: tagRow.implicitWidth + 20
        height: tagRow.implicitHeight + 10
        radius: 9
        color: Theme.colors.glass
        border.width: 1
        border.color: M.withAlpha(Theme.colors.accent, 0.42)
        Behavior on opacity { NumberAnimation { duration: 120 } }
        x: root.selectedLabel
           ? Math.max(8, Math.min(root.width - width - 8, root.selectedLabel.x - width / 2))
           : 0
        y: root.selectedLabel ? Math.max(8, root.selectedLabel.y - height - 10) : 0
        Row {
            id: tagRow
            anchors.centerIn: parent
            spacing: 7
            Rectangle {
                width: 7
                height: 7
                radius: 3.5
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.colors.accent
            }
            Text {
                text: root.selectedLabel ? root.selectedLabel.text : ""
                color: Theme.colors.text
                font.family: Theme.fontText
                font.pixelSize: 11
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    // ==================================================================
    // Pointer handlers (one clean path for mouse, touch and stylus)
    // ==================================================================
    // Pointer events that follow a wheel/scroll gesture can be reported with
    // the TouchPad device on macOS (and some other platforms). Every handler
    // below must include PointerDevice.TouchPad, otherwise orbiting, panning,
    // selection and hover stop matching after the user zooms with a scroll
    // wheel or trackpad.

    HoverHandler {
        id: hover
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        cursorShape: (pointer.dragging || pointer.orbitActive || pointer.panActive)
                     ? Qt.ClosedHandCursor
                     : (root.hoverKind !== "none"
                        ? Qt.PointingHandCursor
                        : (root.tool === "wire" ? Qt.CrossCursor : Qt.ArrowCursor))
        onPointChanged: root.updateHover(point.position.x, point.position.y)
        onHoveredChanged: {
            if (!hovered)
                root.clearHover();
        }
    }

    TapHandler {
        id: tap
        acceptedButtons: Qt.LeftButton
        acceptedModifiers: Qt.NoModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus | PointerDevice.TouchScreen
        gesturePolicy: TapHandler.DragThreshold
        dragThreshold: 5
        onPressedChanged: {
            if (pressed)
                root.beginPress(tap.point.position.x, tap.point.position.y);
            else
                root.pressReleased();
        }
        onTapped: root.handleTap()
    }

    DragHandler {
        id: leftDrag
        target: null
        acceptedButtons: Qt.LeftButton
        acceptedModifiers: Qt.NoModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus | PointerDevice.TouchScreen
        dragThreshold: 5
        onActiveChanged: {
            if (active)
                root.beginDrag(leftDrag.centroid.pressPosition.x, leftDrag.centroid.pressPosition.y);
            else
                root.endDrag(leftDrag.centroid.position.x, leftDrag.centroid.position.y);
        }
        onCentroidChanged: {
            if (active)
                root.dragMove(leftDrag.centroid.position.x, leftDrag.centroid.position.y);
        }
    }

    DragHandler {
        id: rightDrag
        target: null
        acceptedButtons: Qt.RightButton
        acceptedModifiers: Qt.NoModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus | PointerDevice.TouchScreen
        dragThreshold: 3
        onActiveChanged: {
            if (active) {
                root.cancelInteraction();
                root.beginOrbit(rightDrag.centroid.position.x, rightDrag.centroid.position.y);
            } else {
                root.endOrbit();
            }
        }
        onCentroidChanged: {
            if (active)
                root.dragOrbit(rightDrag.centroid.position.x, rightDrag.centroid.position.y);
        }
    }

    DragHandler {
        id: shiftDrag
        target: null
        acceptedButtons: Qt.LeftButton
        acceptedModifiers: Qt.ShiftModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus | PointerDevice.TouchScreen
        dragThreshold: 4
        onActiveChanged: {
            if (active) {
                root.cancelInteraction();
                root.beginPan(shiftDrag.centroid.position.x, shiftDrag.centroid.position.y);
            } else {
                root.endPan();
            }
        }
        onCentroidChanged: {
            if (active)
                root.dragPan(shiftDrag.centroid.position.x, shiftDrag.centroid.position.y);
        }
    }

    DragHandler {
        id: middleDrag
        target: null
        acceptedButtons: Qt.MiddleButton
        acceptedModifiers: Qt.NoModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        dragThreshold: 3
        onActiveChanged: {
            if (active) {
                root.cancelInteraction();
                root.beginPan(middleDrag.centroid.position.x, middleDrag.centroid.position.y);
            } else {
                root.endPan();
            }
        }
        onCentroidChanged: {
            if (active)
                root.dragPan(middleDrag.centroid.position.x, middleDrag.centroid.position.y);
        }
    }

    PinchHandler {
        id: pinch
        target: null
        onActiveChanged: {
            if (active) {
                root.cancelInteraction();
                root.clearHover();
            } else {
                root.endPan();
            }
        }
        onScaleChanged: function(delta) {
            if (delta > 0)
                root.zoomBy(1.0 / delta);
        }
        onTranslationChanged: function(delta) {
            root.panByPixels(delta.x, delta.y);
        }
        rotationAxis.enabled: false
    }

    WheelHandler {
        id: wheel
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: function(event) {
            var dy = event.pixelDelta.y;
            if (dy === 0)
                dy = event.angleDelta.y / 2.0;
            if (dy !== 0)
                root.zoomBy(Math.exp(-dy * 0.0024));
        }
    }
}
