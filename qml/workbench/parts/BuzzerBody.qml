import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Active buzzer: black can on a small PCB with animated sound rings when on.
Node {
    id: root
    property var part: null

    readonly property bool on: !!(part && part.state && part.state.on === true)
    readonly property bool reduceMotion: part ? part.reduceMotion : false
    readonly property real phase: part ? part.pulse : 0
    readonly property color waveColor: "#fbbf24"

    // Small dark carrier PCB.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.05, 0)
        scale: M.cube(1.5, 0.1, 1.2)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#0e1a16"
            roughness: 0.48
            metalness: 0.06
            specularAmount: 0.55
        }
    }
    // Gold terminal posts at the pins.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.46
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.16, 0)
                scale: M.cylinder(0.047, 0.14)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Black can (vibrates subtly while sounding).
    Node {
        id: can
        x: root.on && !root.reduceMotion ? 0.012 * Math.sin(root.phase * Math.PI * 8) : 0
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.36, 0)
            scale: M.cylinder(0.42, 0.52)
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            castsShadows: true
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: "#14171d"
                roughness: 0.4
                metalness: 0.12
                clearcoatAmount: 0.3
                clearcoatRoughnessAmount: 0.35
            }
        }
        // Top rim ring and sound hole.
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.625, 0)
            scale: M.cylinder(0.32, 0.03)
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#222831"
                roughness: 0.35
                metalness: 0.25
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.635, 0)
            scale: M.cylinder(0.14, 0.035)
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#030405"
                roughness: 0.75
            }
        }
        // Small white polarity mark on the side.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0.28, 0.36, 0.3)
            eulerRotation: Qt.vector3d(0, 42, 0)
            scale: M.cube(0.2, 0.035, 0.12)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#d7dce3"
                roughness: 0.5
            }
        }
    }
    // Expanding sound rings above the hole while sounding.
    Repeater3D {
        model: 3
        delegate: Node {
            required property int modelData
            readonly property real ph: root.reduceMotion ? 0.42
                                                          : ((root.phase + modelData / 3.0) % 1.0)
            visible: root.on
            position: Qt.vector3d(0, 0.68 + ph * 0.38, 0)
            Model {
                source: "#Cylinder"
                scale: {
                    var r = 0.18 + parent.ph * 0.5;
                    return M.cylinder(r, 0.018);
                }
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.withAlpha(root.waveColor, 0.7)
                    emissiveFactor: M.scaledColorVector(root.waveColor, 2.4)
                    roughness: 0.4
                    alphaMode: PrincipledMaterial.Blend
                    opacity: (1.0 - parent.ph) * 0.62
                }
            }
        }
    }
}
