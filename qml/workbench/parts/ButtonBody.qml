import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Momentary tactile push button: dark square base, metal frame and a round
// accent-coloured cap that travels down while held.
Node {
    id: root
    property var part: null

    readonly property bool pressed: !!(part && part.pressed)
    readonly property bool reduceMotion: part ? part.reduceMotion : false
    readonly property color capColor: part ? M.mixColors(part.accent, "#ffffff", 0.06) : "#22d3ee"

    // Square body.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.14, 0)
        scale: M.cube(1.14, 0.28, 1.14)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#181c24"
            roughness: 0.46
            metalness: 0.1
            specularAmount: 0.6
        }
    }
    // Metal cover plate.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.315, 0)
        scale: M.cube(0.96, 0.07, 0.96)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#9aa3ae"
            metalness: 0.86
            roughness: 0.3
            clearcoatAmount: 0.2
        }
    }
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.38
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.345, 0)
                scale: M.cylinder(0.035, 0.025)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#6d7580"
                    metalness: 0.85
                    roughness: 0.35
                }
            }
        }
    }
    // Accent cap, moving down when pressed.
    Node {
        id: cap
        y: root.pressed ? 0.375 : 0.46
        Behavior on y {
            enabled: !root.reduceMotion
            NumberAnimation { duration: 85; easing.type: Easing.OutQuad }
        }
        Model {
            source: "#Cylinder"
            scale: M.cylinder(0.33, 0.2)
            castsShadows: true
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: root.capColor
                roughness: 0.32
                metalness: 0.05
                clearcoatAmount: 0.55
                clearcoatRoughnessAmount: 0.25
                emissiveFactor: root.pressed
                                ? M.scaledColorVector(root.capColor, 0.55)
                                : Qt.vector3d(0.02, 0.02, 0.02)
            }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 0.09, 0)
            scale: Qt.vector3d(0.32 * 2 / 100, 0.12 * 2 / 100, 0.32 * 2 / 100)
            castsShadows: true
            pickable: true
            objectName: "comp:" + (root.part ? root.part.componentId : "")
            materials: PrincipledMaterial {
                baseColor: root.capColor
                roughness: 0.3
                clearcoatAmount: 0.7
                emissiveFactor: root.pressed
                                ? M.scaledColorVector(root.capColor, 0.6)
                                : Qt.vector3d(0.02, 0.02, 0.02)
            }
        }
    }
    // Glow ring under the cap while held.
    Node {
        opacity: root.pressed ? 1.0 : 0.0
        Behavior on opacity {
            enabled: !root.reduceMotion
            NumberAnimation { duration: 110 }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.36, 0)
            scale: M.cylinder(0.44, 0.02)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.capColor
                emissiveFactor: M.scaledColorVector(root.capColor, 2.2)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.75
            }
        }
    }
    // Gold legs at the catalog pin positions.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.66
            y: 0.2
            Model {
                source: "#Cube"
                scale: M.cube(0.2, 0.05, 0.085)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
}
