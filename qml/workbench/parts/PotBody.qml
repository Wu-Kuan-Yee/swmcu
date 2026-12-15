import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Rotary potentiometer: blue square body, metal shaft and a knob whose pointer
// follows the configured value (0..1).
Node {
    id: root
    property var part: null

    readonly property real value: part && part.props && part.props.value !== undefined
                                  ? M.clamp(Number(part.props.value), 0, 1) : 0.5
    readonly property bool reduceMotion: part ? part.reduceMotion : false

    // Mounting plate.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.04, -0.02)
        scale: M.cube(1.62, 0.08, 1.5)
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#151a22"
            roughness: 0.48
            metalness: 0.1
        }
    }
    // Blue body.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.3, -0.06)
        scale: M.cube(1.46, 0.5, 1.32)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#2c6bc0"
            roughness: 0.38
            metalness: 0.18
            clearcoatAmount: 0.35
            clearcoatRoughnessAmount: 0.3
        }
    }
    // Dark top plate.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.57, -0.06)
        scale: M.cube(1.2, 0.05, 1.06)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#1b2029"
            roughness: 0.42
            metalness: 0.25
        }
    }
    // Gold terminals to the three front pins.
    Repeater3D {
        model: [-0.56, 0, 0.56]
        delegate: Node {
            required property real modelData
            x: modelData
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.2, 0.66)
                scale: M.cube(0.095, 0.06, 0.36)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Metal shaft.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.73, -0.06)
        scale: M.cylinder(0.14, 0.36)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: "#c3c9d1"
            metalness: 0.92
            roughness: 0.24
        }
    }
    // Knob.
    Node {
        id: knob
        position: Qt.vector3d(0, 0.9, -0.06)
        eulerRotation: Qt.vector3d(0, -135 + 270 * root.value, 0)
        Behavior on eulerRotation {
            enabled: !root.reduceMotion
            Vector3dAnimation { duration: 120; easing.type: Easing.OutCubic }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.13, 0)
            scale: M.cylinder(0.42, 0.26)
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            castsShadows: true
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: "#20252d"
                roughness: 0.34
                metalness: 0.25
                clearcoatAmount: 0.4
                clearcoatRoughnessAmount: 0.3
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.015, 0)
            scale: M.cylinder(0.44, 0.035)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#9aa3ae"
                metalness: 0.85
                roughness: 0.32
            }
        }
        // Pointer stripe on top.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.268, 0.2)
            scale: M.cube(0.075, 0.03, 0.36)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#eef2f6"
                roughness: 0.4
                emissiveFactor: Qt.vector3d(0.16, 0.18, 0.2)
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.272, 0)
            scale: M.cylinder(0.11, 0.02)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.part ? root.part.accent : "#22d3ee"
                emissiveFactor: root.part
                                ? M.scaledColorVector(root.part.accent, 0.6)
                                : Qt.vector3d(0.2, 0.8, 0.9)
                roughness: 0.35
            }
        }
    }
}
