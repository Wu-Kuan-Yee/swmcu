import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Hobby servo: blue body, mounting foot, shaft and a white horn that follows
// the simulated angle (0..180 degrees).
Node {
    id: root
    property var part: null

    readonly property real angle: part && part.state && part.state.angle !== undefined
                                  ? M.clamp(Number(part.state.angle), 0, 180) : 0
    readonly property bool reduceMotion: part ? part.reduceMotion : false

    // Mounting base.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.06, -0.14)
        scale: M.cube(1.7, 0.12, 1.8)
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#161a21"
            roughness: 0.46
            metalness: 0.1
        }
    }
    // Front connector foot with the three pins on top.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.08, 0.68)
        scale: M.cube(1.24, 0.16, 0.42)
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#1b2028"
            roughness: 0.46
            metalness: 0.1
        }
    }
    // Blue body.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.72, -0.22)
        scale: M.cube(1.22, 1.16, 1.06)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#2c6bc0"
            roughness: 0.38
            metalness: 0.18
            clearcoatAmount: 0.3
            clearcoatRoughnessAmount: 0.32
        }
    }
    // Side screws.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            position: Qt.vector3d(modelData * 0.62, 0.72, -0.22)
            Model {
                source: "#Cylinder"
                eulerRotation: Qt.vector3d(0, 0, 90)
                scale: M.cylinder(0.09, 0.05)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#b7bec8"
                    metalness: 0.9
                    roughness: 0.3
                }
            }
        }
    }
    // Dark gearbox cap.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 1.36, -0.22)
        scale: M.cube(1.02, 0.13, 0.86)
        castsShadows: true
        materials: PrincipledMaterial {
            baseColor: "#1c2129"
            roughness: 0.44
            metalness: 0.15
        }
    }
    // Shaft boss and shaft.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 1.44, -0.22)
        scale: M.cylinder(0.19, 0.05)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#232932"
            roughness: 0.42
            metalness: 0.25
        }
    }
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 1.53, -0.22)
        scale: M.cylinder(0.12, 0.16)
        castsShadows: true
        materials: PrincipledMaterial {
            baseColor: "#cfd5dc"
            metalness: 0.93
            roughness: 0.22
        }
    }
    // White horn arm.
    Node {
        id: horn
        position: Qt.vector3d(0, 1.62, -0.22)
        eulerRotation: Qt.vector3d(0, 90 + root.angle, 0)
        Behavior on eulerRotation {
            enabled: !root.reduceMotion
            Vector3dAnimation { duration: 140; easing.type: Easing.OutCubic }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.03, 0)
            scale: M.cylinder(0.2, 0.1)
            castsShadows: true
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            materials: PrincipledMaterial {
                baseColor: "#e9edf1"
                roughness: 0.38
                metalness: 0.05
            }
        }
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.03, 0.5)
            scale: M.cube(0.16, 0.07, 0.86)
            castsShadows: true
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            materials: PrincipledMaterial {
                baseColor: "#e9edf1"
                roughness: 0.38
                metalness: 0.05
            }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 0.03, 0.93)
            scale: M.sphere(0.105)
            castsShadows: true
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            materials: PrincipledMaterial {
                baseColor: "#e9edf1"
                roughness: 0.38
            }
        }
        Repeater3D {
            model: [0.42, 0.72]
            delegate: Node {
                required property real modelData
                position: Qt.vector3d(0, 0.07, modelData)
                Model {
                    source: "#Cylinder"
                    scale: M.cylinder(0.04, 0.03)
                    castsShadows: false
                    materials: PrincipledMaterial {
                        baseColor: "#9aa3ae"
                        roughness: 0.5
                    }
                }
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.09, 0)
            scale: M.cylinder(0.07, 0.04)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: M.MAT.gold
                metalness: 0.92
                roughness: 0.28
            }
        }
    }
}
