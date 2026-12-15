import QtQuick
import QtQuick3D
import "WorkbenchMath.js" as M
import "parts"

// One bench component: transform, selection underglow, chosen body model,
// generous pick proxy and gold pin targets.
Node {
    id: root

    property string componentId: ""
    property string partId: ""
    property string kind: ""
    property real posX: 0
    property real posZ: 0
    property real yaw: 0
    property bool selected: false
    property var props: ({})
    property var state: ({})
    property bool pressed: false
    property bool reduceMotion: false
    property real pulse: 0
    property string hoverPinKey: ""
    property string startKey: ""
    property color accent: Theme.colors.accent

    readonly property var def: Library.part(partId)
    readonly property real partW: def.width !== undefined ? Number(def.width) : 1.6
    readonly property real partD: def.depth !== undefined ? Number(def.depth) : 1.2
    readonly property var pins: def.pins !== undefined ? def.pins : []
    readonly property real bodyH: M.partHeight(kind)
    readonly property real haloRadius: Math.max(partW, partD) * 0.55 + 0.26

    position: Qt.vector3d(posX, 0, posZ)
    eulerRotation: Qt.vector3d(0, yaw, 0)

    // ---- Soft contact shadow -------------------------------------------------
    // Layered translucent discs offset away from the key light fake a soft
    // contact shadow under the part.
    Node {
        id: shadowRoot
        readonly property real offX: 0.14 + root.bodyH * 0.22
        readonly property real offZ: -0.11 - root.bodyH * 0.2
        Repeater3D {
            model: [
                { k: 1.0, grow: 0.44, a: 0.08 },
                { k: 0.85, grow: 0.24, a: 0.13 },
                { k: 0.7, grow: 0.06, a: 0.18 }
            ]
            delegate: Node {
                required property var modelData
                position: Qt.vector3d(shadowRoot.offX * modelData.k, 0.007, shadowRoot.offZ * modelData.k)
                Model {
                    source: "#Cylinder"
                    scale: M.cylinder(root.haloRadius - 0.18 + modelData.grow, 0.01)
                    castsShadows: false
                    receivesShadows: false
                    materials: PrincipledMaterial {
                        baseColor: "#03050a"
                        lighting: PrincipledMaterial.NoLighting
                        alphaMode: PrincipledMaterial.Blend
                        opacity: modelData.a * (Theme.dark ? 1.0 : 0.72)
                    }
                }
            }
        }
    }

    // ---- Selection underglow -------------------------------------------------
    Node {
        opacity: root.selected ? 1.0 : 0.0
        visible: opacity > 0.001
        Behavior on opacity {
            enabled: !root.reduceMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.025, 0)
            scale: M.cylinder(root.haloRadius, 0.03)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.accent
                emissiveFactor: M.scaledColorVector(root.accent, 1.7)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.78
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.015, 0)
            scale: M.cylinder(root.haloRadius + 0.42, 0.022)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.accent
                emissiveFactor: M.scaledColorVector(root.accent, 1.0)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.22
            }
        }
    }

    // ---- Body ----------------------------------------------------------------
    Loader3D {
        sourceComponent: {
            switch (root.kind) {
            case "led": return ledComp;
            case "rgb_led": return rgbComp;
            case "resistor": return resistorComp;
            case "button": return buttonComp;
            case "buzzer": return buzzerComp;
            case "potentiometer": return potComp;
            case "seven_segment": return sevenSegComp;
            case "dc_motor": return motorComp;
            case "servo": return servoComp;
            case "ldr": return ldrComp;
            case "temp_sensor": return tempComp;
            default: return null;
            }
        }
    }
    Component { id: ledComp; LedBody { part: root } }
    Component { id: rgbComp; RgbLedBody { part: root } }
    Component { id: resistorComp; ResistorBody { part: root } }
    Component { id: buttonComp; ButtonBody { part: root } }
    Component { id: buzzerComp; BuzzerBody { part: root } }
    Component { id: potComp; PotBody { part: root } }
    Component { id: sevenSegComp; SevenSegBody { part: root } }
    Component { id: motorComp; MotorBody { part: root } }
    Component { id: servoComp; ServoBody { part: root } }
    Component { id: ldrComp; LdrBody { part: root } }
    Component { id: tempComp; TempBody { part: root } }

    // ---- Transparent pick proxy ----------------------------------------------
    // Covers the whole visible body so the lens, cap, can or horn are always
    // clickable even where the detailed meshes are thin. It is fully
    // transparent (no visual effect) and pickable; pins still win through the
    // screen-space pin test in WorkbenchView.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, (root.bodyH + 0.1) * 0.5, 0)
        scale: M.cube(root.partW + 0.16, root.bodyH + 0.1, root.partD + 0.16)
        visible: true
        pickable: true
        objectName: "comp:" + root.componentId
        castsShadows: false
        receivesShadows: false
        materials: PrincipledMaterial {
            baseColor: "#000000"
            lighting: PrincipledMaterial.NoLighting
            alphaMode: PrincipledMaterial.Blend
            // Barely non-zero so renderers keep the mesh in the pick pass; it is
            // visually indistinguishable from fully transparent.
            opacity: 0.004
        }
    }

    // ---- Pin targets ---------------------------------------------------------
    PinSet {
        componentId: root.componentId
        pins: root.pins
        hoverKey: root.hoverPinKey
        startKey: root.startKey
        pulse: root.pulse
        accent: root.accent
        pinRadius: 0.1
    }
}
