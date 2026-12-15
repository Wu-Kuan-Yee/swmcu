import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Temperature sensor breakout: small PCB, TO-92 sensor and a warm indicator
// LED whose glow follows the configured temperature.
Node {
    id: root
    property var part: null

    readonly property real level: {
        if (part && part.state && part.state.value !== undefined)
            return M.clamp(Number(part.state.value), 0, 1);
        if (part && part.props && part.props.temperature !== undefined)
            return M.clamp((Number(part.props.temperature) - 10) / 35, 0, 1);
        return 0.4;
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
            baseColor: "#13253f"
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
    // TO-92 package: rounded back with a flat front face.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, 0.36, -0.22)
        scale: M.cylinder(0.21, 0.5)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: "#15181d"
            roughness: 0.42
            metalness: 0.05
            clearcoatAmount: 0.3
            clearcoatRoughnessAmount: 0.35
        }
    }
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.38, -0.08)
        scale: M.cube(0.3, 0.34, 0.06)
        castsShadows: true
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        materials: PrincipledMaterial {
            baseColor: "#1a1e24"
            roughness: 0.42
            metalness: 0.05
            clearcoatAmount: 0.3
        }
    }
    // Metallic marking strip on the flat face.
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.4, -0.045)
        scale: M.cube(0.22, 0.14, 0.015)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: "#b9c0c9"
            roughness: 0.45
            metalness: 0.35
        }
    }
    // Three legs down to the PCB.
    Repeater3D {
        model: [-0.1, 0, 0.1]
        delegate: Node {
            required property real modelData
            x: modelData
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.14, -0.14)
                scale: M.cube(0.035, 0.16, 0.035)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.tin
                    metalness: 0.9
                    roughness: 0.3
                }
            }
        }
    }
    // Indicator LED, glowing warmer at higher readings.
    Model {
        source: "#Sphere"
        position: Qt.vector3d(0.44, 0.14, 0.16)
        scale: M.sphere(0.07)
        castsShadows: false
        materials: PrincipledMaterial {
            baseColor: root.level > 0.4 ? "#fde68a" : "#4a3b1c"
            emissiveFactor: M.scaledColorVector("#fbbf24", 0.3 + 2.5 * root.level)
            roughness: 0.25
            clearcoatAmount: 0.6
        }
    }
    // Small pull-up resistor.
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
