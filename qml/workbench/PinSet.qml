import QtQuick
import QtQuick3D
import "WorkbenchMath.js" as M

// Gold pin targets for one component. Positions are local catalog positions,
// so the parent Node's position/rotation puts every pin exactly where the
// controller computes wire endpoints.
Node {
    id: root
    property string componentId: ""
    property var pins: []
    property string hoverKey: ""
    property string startKey: ""
    property real pulse: 0.0
    property color accent: Theme.colors.accent
    property real pinRadius: 0.1
    property bool toolIsWire: false
    property bool toolIsSolder: false

    Repeater3D {
        model: root.pins
        delegate: Node {
            id: pinNode
            property var pin: modelData
            property string pinId: pin && pin.id !== undefined ? String(pin.id) : ""
            property string key: root.componentId + "|" + pinId
            property bool isHover: root.hoverKey === key
            property bool isStart: root.startKey === key
            property bool hot: isHover || isStart
            position: Qt.vector3d(pin ? pin.x : 0, pin ? pin.y : 0, pin ? pin.z : 0)

            // Physical gold pin head. This is the pickable object carrying the
            // pin identity; a generous screen-space radius is added in QML.
            Model {
                source: "#Sphere"
                scale: Qt.vector3d(root.pinRadius * 2.0 / 100,
                                   root.pinRadius * 2.0 / 100,
                                   root.pinRadius * 2.0 / 100)
                pickable: true
                objectName: "pin:" + root.componentId + ":" + pinNode.pinId
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: pinNode.hot ? "#ffe9a8" : M.MAT.gold
                    metalness: 0.78
                    roughness: pinNode.hot ? 0.24 : 0.36
                    emissiveFactor: pinNode.hot
                                    ? M.scaledColorVector(root.accent, 0.8)
                                    : Qt.vector3d(0.11, 0.08, 0.02)
                    clearcoatAmount: 0.25
                }
            }

            // Hover halo.
            Model {
                source: "#Sphere"
                visible: pinNode.isHover && !pinNode.isStart
                scale: {
                    var r = 0.2 + 0.025 * Math.sin(root.pulse * Math.PI * 2)
                    return Qt.vector3d(r * 2 / 100, r * 2 / 100, r * 2 / 100)
                }
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.withAlpha(root.accent, 0.35)
                    emissiveFactor: M.scaledColorVector(root.accent, 1.3)
                    roughness: 0.4
                    alphaMode: PrincipledMaterial.Blend
                    opacity: 0.42
                }
            }

            // Active wire-start beacon: a pulsing halo plus a thin light beam so
            // the first pin stays obvious while picking the second one.
            Model {
                source: "#Sphere"
                visible: pinNode.isStart
                scale: {
                    var r = 0.3 + 0.07 * Math.sin(root.pulse * Math.PI * 2)
                    return Qt.vector3d(r * 2 / 100, r * 2 / 100, r * 2 / 100)
                }
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.withAlpha(root.accent, 0.5)
                    emissiveFactor: M.scaledColorVector(root.accent, 2.0)
                    roughness: 0.4
                    alphaMode: PrincipledMaterial.Blend
                    opacity: 0.55 + 0.25 * Math.sin(root.pulse * Math.PI * 2)
                }
            }
            Model {
                source: "#Cylinder"
                visible: pinNode.isStart
                position: Qt.vector3d(0, 0.46, 0)
                scale: Qt.vector3d(0.05 / 100, 0.92 / 100, 0.05 / 100)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.withAlpha(root.accent, 0.55)
                    emissiveFactor: M.scaledColorVector(root.accent, 2.2)
                    roughness: 0.4
                    alphaMode: PrincipledMaterial.Blend
                    opacity: 0.5 + 0.2 * Math.sin(root.pulse * Math.PI * 2)
                }
            }
        }
    }
}
