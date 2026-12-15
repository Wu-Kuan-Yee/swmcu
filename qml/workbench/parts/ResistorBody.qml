import QtQuick
import QtQuick3D
import "../WorkbenchMath.js" as M

// Axial through-hole resistor lying along X with four colour bands.
Node {
    id: root
    property var part: null

    readonly property var bands: M.resistorBands(part && part.props ? part.props.resistance : "330")
    readonly property real bodyY: 0.2

    // Beige body with rounded ends.
    Model {
        source: "#Cylinder"
        position: Qt.vector3d(0, root.bodyY, 0)
        eulerRotation: Qt.vector3d(0, 0, 90)
        scale: M.cylinder(0.17, 0.86)
        pickable: true
        objectName: "comp:" + (root.part ? root.part.componentId : "")
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: M.MAT.beige
            roughness: 0.5
            metalness: 0.02
            specularAmount: 0.45
        }
    }
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            position: Qt.vector3d(modelData * 0.43, root.bodyY, 0)
            Model {
                source: "#Sphere"
                scale: M.sphere(0.17)
                castsShadows: true
                materials: PrincipledMaterial {
                    baseColor: M.MAT.beige
                    roughness: 0.5
                }
            }
            // Metal lead out to the pin.
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(modelData * 0.33, 0, 0)
                eulerRotation: Qt.vector3d(0, 0, 90)
                scale: M.cylinder(0.034, 0.44)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.tin
                    metalness: 0.9
                    roughness: 0.28
                }
            }
        }
    }
    // Colour bands wrapped around the body.
    Repeater3D {
        model: [0, 1, 2, 3]
        delegate: Node {
            required property int modelData
            position: Qt.vector3d(-0.27 + modelData * 0.17, root.bodyY, 0)
            eulerRotation: Qt.vector3d(0, 0, 90)
            Model {
                source: "#Cylinder"
                scale: M.cylinder(0.176, 0.078)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: root.bands[parent.modelData] !== undefined ? root.bands[parent.modelData] : "#888888"
                    roughness: 0.42
                    metalness: 0.05
                    clearcoatAmount: 0.4
                }
            }
        }
    }
}
