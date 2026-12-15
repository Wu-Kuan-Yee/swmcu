import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Photoresistor breakout: small PCB, serpentine sensor disc under a clear dome
// and a brightness indicator LED.
Node {
    id: root
    property var part: null

    readonly property real level: {
        if (part && part.state && part.state.value !== undefined)
            return M.clamp(Number(part.state.value), 0, 1);
        if (part && part.props && part.props.light !== undefined)
            return M.clamp(Number(part.props.light), 0, 1);
        return 0.5;
    }

    // PCB.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.05, -0.08)
        scale: M.cube(1.5, 0.1, 1.2)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#0d4a35"
            roughness: 0.46
            metalness: 0.08
            specularAmount: 0.55
        }
    }
    // Gold pin legs.
    Repeater3D {
        model: [-0.56, 0, 0.56]
        delegate: Node {
            required property real modelData
            x: modelData
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.19, 0.63)
                scale: M.cube(0.095, 0.055, 0.3)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
        }
    }
    // Ceramic sensor disc with serpentine track.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.14, -0.24)
        scale: M.cylinder(0.32, 0.08)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: M.MAT.ceramic
            roughness: 0.4
            metalness: 0.05
        }
    }
    Repeater3D {
        model: [-0.16, -0.055, 0.055, 0.16]
        delegate: Node {
            required property real modelData
            x: modelData
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.19, -0.24)
                scale: M.cube(0.07, 0.028, 0.42)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#b45309"
                    roughness: 0.42
                    metalness: 0.15
                }
            }
        }
    }
    Repeater3D {
        model: [-0.24, 0.24]
        delegate: Node {
            required property real modelData
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.19, modelData)
                scale: M.cube(0.34, 0.028, 0.07)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#b45309"
                    roughness: 0.42
                    metalness: 0.15
                }
            }
        }
    }
    // Clear protective dome over the sensor.
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0, 0.2, -0.24)
        scale: Qt.vector3d(0.34 * 2 / 100, 0.19 * 2 / 100, 0.34 * 2 / 100)
        castsShadows: false
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: "#d9efff"
            roughness: 0.05
            clearcoatAmount: 1.0
            clearcoatRoughnessAmount: 0.04
            specularAmount: 0.9
            alphaMode: PrincipledMaterial.Blend
            opacity: 0.24
        }
    }
    // Indicator LED (brighter in more light).
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0.44, 0.14, 0.16)
        scale: M.sphere(0.07)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: root.level > 0.3 ? "#a7f3d0" : "#23453c"
            emissiveFactor: M.scaledColorVector("#34d399", 0.25 + 2.4 * root.level)
            roughness: 0.25
            clearcoatAmount: 0.6
        }
    }
    // Small bias resistor.
    Model {
        source: "#Cube"
        position: Qt.vector3d(-0.38, 0.13, 0.2)
        scale: M.cube(0.28, 0.06, 0.14)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#14171c"
            roughness: 0.45
        }
    }
}
