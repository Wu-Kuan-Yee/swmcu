import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Common-cathode RGB LED: clear dome over three emitters.
Node {
    id: root
    property var part: null

    readonly property bool rOn: !!(part && part.state && part.state.r === true)
    readonly property bool gOn: !!(part && part.state && part.state.g === true)
    readonly property bool bOn: !!(part && part.state && part.state.b === true)
    readonly property bool anyOn: rOn || gOn || bOn
    readonly property color mixColor: Qt.rgba(rOn ? 1 : 0.07, gOn ? 1 : 0.07, bOn ? 1 : 0.07, 1)
    readonly property vector3d mixVector: Qt.vector3d(rOn ? 1 : 0.07, gOn ? 1 : 0.07, bOn ? 1 : 0.07)

    // Dark carrier base.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.1, -0.08)
        scale: M.cube(1.62, 0.2, 0.86)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#181d25"
            roughness: 0.46
            metalness: 0.08
            specularAmount: 0.6
        }
    }
    // Short gold lead tabs for the outer pins.
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * 0.66
            y: 0.22
            Model {
                source: "#Cube"
                scale: M.cube(0.16, 0.045, 0.08)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Three internal emitters.
    Repeater3D {
        model: [
            { ex: -0.12, ey: 0.37, ez: -0.17, ch: "r" },
            { ex: 0.0, ey: 0.43, ez: -0.24, ch: "g" },
            { ex: 0.12, ey: 0.37, ez: -0.17, ch: "b" }
        ]
        delegate: Node {
            required property var modelData
            readonly property bool lit: modelData.ch === "r" ? root.rOn : (modelData.ch === "g" ? root.gOn : root.bOn)
            readonly property color channel: modelData.ch === "r" ? "#ff2a17" : (modelData.ch === "g" ? "#1ee07a" : "#2b6bff")
            position: Qt.vector3d(modelData.ex, modelData.ey, modelData.ez)
            Model {
                source: "#Sphere"
                scale: M.sphere(0.095)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: parent.lit ? M.lighten(parent.channel, 0.3) : M.darken(parent.channel, 0.72)
                    emissiveFactor: parent.lit ? M.scaledColorVector(parent.channel, 4.0) : Qt.vector3d(0, 0, 0)
                    roughness: 0.3
                }
            }
        }
    }
    // Clear dome tinted by the mixed colour.
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0, 0.44, -0.2)
        scale: Qt.vector3d(0.31 * 2 / 100, 0.34 * 2 / 100, 0.31 * 2 / 100)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: root.anyOn ? M.mixColors(root.mixColor, "#ffffff", 0.45) : "#cdd8e4"
            emissiveFactor: root.anyOn ? root.mixVector.times(2.1)
                                       : Qt.vector3d(0.02, 0.025, 0.03)
            roughness: 0.07
            clearcoatAmount: 1.0
            clearcoatRoughnessAmount: 0.05
            specularAmount: 0.9
            alphaMode: PrincipledMaterial.Blend
            opacity: root.anyOn ? 0.56 : 0.42
        }
    }
    PointLight {
        position: Qt.vector3d(0, 0.62, -0.15)
        color: root.mixColor
        brightness: root.anyOn ? 4.2 : 0.0
        constantFade: 1.0
        linearFade: 0.3
        quadraticFade: 1.1
        castsShadow: false
    }
}
