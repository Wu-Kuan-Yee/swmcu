import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// 5 mm indicator LED: dark base, gold leads and an emissive domed lens.
Node {
    id: root
    property var part: null

    readonly property var led: M.ledColor(part && part.props ? part.props.color : "red")
    readonly property bool on: !!(part && part.state && part.state.on === true)
    readonly property color glowColor: led.glow
    readonly property real coreScale: on ? 1.0 : 0.0

    // Dark plastic base.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.11, 0)
        scale: M.cylinder(0.42, 0.22)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#191e26"
            roughness: 0.46
            metalness: 0.08
            specularAmount: 0.6
        }
    }
    // Faint flange ring at the base of the lens.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.235, 0)
        scale: M.cylinder(0.44, 0.05)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#232a34"
            roughness: 0.4
            metalness: 0.15
        }
    }
    // Gold leads from the base to the catalog pin positions.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.53
            y: 0.22
            Model {
                source: "#Cube"
                scale: M.cube(0.28, 0.045, 0.08)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Inner emitter core, visible through the lens.
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0, 0.42, 0)
        scale: M.sphere(0.15)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: root.on ? M.lighten(root.led.body, 0.35) : "#2a1010"
            emissiveFactor: root.on ? M.scaledColorVector(root.glowColor, 4.2) : Qt.vector3d(0, 0, 0)
            roughness: 0.3
            metalness: 0.0
        }
    }
    // Domed tinted lens.
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0, 0.46, 0)
        scale: Qt.vector3d(0.36 * 2 / 100, 0.4 * 2 / 100, 0.36 * 2 / 100)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: root.on ? M.lighten(root.led.body, 0.18) : root.led.off
            emissiveFactor: root.on
                             ? M.scaledColorVector(root.glowColor, 2.6)
                             : M.scaledColorVector(root.led.off, 0.08)
            roughness: root.on ? 0.1 : 0.16
            metalness: 0.0
            clearcoatAmount: 1.0
            clearcoatRoughnessAmount: 0.06
            specularAmount: 0.85
            alphaMode: PrincipledMaterial.Blend
            opacity: root.on ? 0.93 : 0.88
        }
    }
    // Coloured light spilling onto the desk and nearby wires when lit.
    PointLight {
        position: Qt.vector3d(0, 0.62, 0)
        color: root.glowColor
        brightness: root.on ? 4.6 : 0.0
        constantFade: 1.0
        linearFade: 0.3
        quadraticFade: 1.1
        castsShadow: false
    }
}
