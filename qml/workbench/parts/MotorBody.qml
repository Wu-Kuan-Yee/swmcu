import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Small brushed DC motor: metal can, shaft and a spinning three-blade fan.
Node {
    id: root
    property var part: null

    readonly property bool on: !!(part && part.state && part.state.on === true)
    readonly property real speed: part && part.state && part.state.speed !== undefined
                                  ? Number(part.state.speed) : (on ? 1 : 0)
    readonly property bool reduceMotion: part ? part.reduceMotion : false
    readonly property int dir: speed < 0 ? -1 : 1

    // Mount base.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.09, -0.06)
        scale: M.cube(1.5, 0.18, 1.2)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#171b22"
            roughness: 0.46
            metalness: 0.1
        }
    }
    // Gold terminals.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.5
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.2, 0)
                scale: M.cylinder(0.05, 0.1)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Metal can lying along Z.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.66, -0.08)
        eulerRotation: Qt.vector3d(90, 0, 0)
        scale: M.cylinder(0.48, 0.9)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#b8bfc9"
            metalness: 0.9
            roughness: 0.26
            clearcoatAmount: 0.25
            clearcoatRoughnessAmount: 0.2
        }
    }
    // Rear cap and front bearing ring.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.66, -0.55)
        eulerRotation: Qt.vector3d(90, 0, 0)
        scale: M.cylinder(0.43, 0.1)
        castsShadows: true
        materials: PrincipledMaterial {
            baseColor: "#1c2027"
            roughness: 0.48
            metalness: 0.15
        }
    }
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.66, 0.38)
        eulerRotation: Qt.vector3d(90, 0, 0)
        scale: M.cylinder(0.49, 0.07)
        castsShadows: true
        materials: PrincipledMaterial {
            baseColor: "#262c35"
            roughness: 0.42
            metalness: 0.3
        }
    }
    // Shaft.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.66, 0.55)
        eulerRotation: Qt.vector3d(90, 0, 0)
        scale: M.cylinder(0.075, 0.36)
        castsShadows: true
        materials: PrincipledMaterial {
            baseColor: "#cdd3da"
            metalness: 0.93
            roughness: 0.22
        }
    }
    // Fan.
    Node {
        id: fan
        position: Qt.vector3d(0, 0.66, 0.77)
        property real angle: 0
        eulerRotation: Qt.vector3d(0, 0, angle)
        NumberAnimation on angle {
            running: root.on && !root.reduceMotion
            loops: Animation.Infinite
            from: 0
            to: 360 * root.dir
            duration: 420
        }
        Model {
            source: "#Cylinder"
            eulerRotation: Qt.vector3d(90, 0, 0)
            scale: M.cylinder(0.11, 0.1)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#1c2027"
                roughness: 0.42
                metalness: 0.2
            }
        }
        Repeater3D {
            model: [0, 120, 240]
            delegate: Node {
                required property int modelData
                eulerRotation: Qt.vector3d(0, 0, modelData)
                Model {
                    source: "#Cube"
                    position: Qt.vector3d(0, 0.23, 0.01)
                    scale: M.cube(0.115, 0.42, 0.045)
                    castsShadows: false
                    pickable: true
                    objectName: "comp:" + (root.part ? root.part.componentId : "")
                    materials: PrincipledMaterial {
                        baseColor: "#3b4859"
                        roughness: 0.42
                        metalness: 0.15
                        emissiveFactor: Qt.vector3d(0.01, 0.012, 0.016)
                    }
                }
            }
        }
    }
}
