import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Common-cathode seven-segment display: dark body, glossy face and seven
// emissive bars plus the decimal point driven by the simulation bitmask.
Node {
    id: root
    property var part: null

    readonly property int segments: part && part.state && part.state.segments !== undefined
                                    ? Number(part.state.segments) : 0
    readonly property var seg: M.segmentColor(part && part.props ? part.props.color : "red")
    readonly property real digitY: 0.82
    readonly property real digitZ: -0.42

    readonly property var bars: [
        { bit: 0, x: 0.0, z: -0.62, w: 0.52, d: 0.105 },   // a
        { bit: 5, x: -0.38, z: -0.31, w: 0.105, d: 0.46 }, // f
        { bit: 1, x: 0.38, z: -0.31, w: 0.105, d: 0.46 },  // b
        { bit: 6, x: 0.0, z: 0.0, w: 0.52, d: 0.105 },     // g
        { bit: 4, x: -0.38, z: 0.31, w: 0.105, d: 0.46 },  // e
        { bit: 2, x: 0.38, z: 0.31, w: 0.105, d: 0.46 },   // c
        { bit: 3, x: 0.0, z: 0.62, w: 0.52, d: 0.105 },    // d
        { bit: 7, x: 0.64, z: 0.62, w: 0.105, d: 0.105 }   // dp
    ]

    // Carrier PCB.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.05, -0.15)
        scale: M.cube(2.6, 0.1, 3.3)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#0d1727"
            roughness: 0.48
            metalness: 0.08
            specularAmount: 0.55
        }
    }
    // Gold pads where the nine pins meet the PCB.
    Repeater3D {
        model: 9
        delegate: Node {
            required property int modelData
            x: -1.0 + modelData * 0.25
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.115, 1.05)
                scale: M.cube(0.15, 0.03, 0.15)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Display housing.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.41, -0.36)
        scale: M.cube(2.0, 0.62, 2.2)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#1a1e26"
            roughness: 0.42
            metalness: 0.06
            clearcoatAmount: 0.25
            clearcoatRoughnessAmount: 0.4
        }
    }
    // Dark bezel and glossy face.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.745, root.digitZ)
        scale: M.cube(1.86, 0.055, 1.84)
        castsShadows: false
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: "#0b0e13"
            roughness: 0.34
            metalness: 0.15
        }
    }
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.785, root.digitZ)
        scale: M.cube(1.72, 0.022, 1.7)
        castsShadows: false
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: "#0a0c10"
            roughness: 0.12
            metalness: 0.1
            clearcoatAmount: 0.9
            clearcoatRoughnessAmount: 0.08
            specularAmount: 0.9
        }
    }
    // Segment bars.
    Repeater3D {
        model: root.bars
        delegate: Node {
            required property var modelData
            readonly property bool lit: (root.segments & (1 << modelData.bit)) !== 0
            position: Qt.vector3d(modelData.x, root.digitY, root.digitZ + modelData.z)
            Model {
                source: "#Cube"
                scale: M.cube(modelData.w, 0.045, modelData.d)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: parent.lit ? M.lighten(root.seg.lit, 0.2) : root.seg.dim
                    emissiveFactor: parent.lit
                                    ? M.scaledColorVector(root.seg.glow, 3.4)
                                    : M.scaledColorVector(root.seg.glow, 0.05)
                    roughness: 0.32
                    metalness: 0.0
                    clearcoatAmount: 0.5
                }
            }
        }
    }
    // Tiny silkscreen label bar on the front lip.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0.68, 0.112, 0.86)
        scale: M.cube(0.5, 0.02, 0.1)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#cbd4df"
            roughness: 0.55
        }
    }
}
