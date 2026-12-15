import QtQuick
import QtQuick3D
import Swmcu.Scene 1.0
import "WorkbenchMath.js" as M

// A single jumper wire: procedural tube in world space, with optional solder
// beads at both endpoints and selection/solder feedback.
Node {
    id: root

    property string wireId: ""
    property real x1: 0
    property real y1: 0
    property real z1: 0
    property real x2: 0
    property real y2: 0
    property real z2: 0
    property string color: "#ef4444"
    property bool soldered: false
    property bool selected: false
    property string fromComponent: ""
    property string fromPin: ""
    property string toComponent: ""
    property string toPin: ""
    property real flash: 0
    property bool reduceMotion: false
    property bool highQuality: false
    property bool ready: false

    readonly property color wireColor: root.color && root.color.length > 0 ? root.color : "#ef4444"
    readonly property int seed: M.wireSeed(root.fromComponent, root.fromPin, root.toComponent, root.toPin)
    readonly property real radius: M.wireRadius(root.selected) * (root.soldered ? 0.94 : 1.0)
    readonly property real archFactor: root.soldered ? 0.93 : (root.selected ? 1.07 : 1.0)
    readonly property real beadRadius: 0.135 + 0.035 * root.flash
    readonly property bool shadowCaster: false

    // Centerline lookup used for accurate screen-space picking.
    function curvePoint(t) {
        return wireGeo.pointAt(t);
    }

    // The initial model binding also flips `soldered` to true when a project
    // loads; only pulse for real solder toggles after the delegate is ready.
    Component.onCompleted: root.ready = true
    onSolderedChanged: {
        if (root.ready && root.soldered && !root.reduceMotion)
            solderFlash.restart();
    }
    NumberAnimation {
        id: solderFlash
        target: root
        property: "flash"
        from: 1.0
        to: 0.0
        duration: 560
        easing.type: Easing.OutCubic
    }

    // The tube geometry is world-space, so this node must stay at the origin.
    Model {
        id: tube
        pickable: true
        objectName: "wire:" + root.wireId
        castsShadows: false
        receivesShadows: false
        geometry: WireGeometry {
            id: wireGeo
            start: Qt.vector3d(root.x1, root.y1, root.z1)
            end: Qt.vector3d(root.x2, root.y2, root.z2)
            radius: root.radius
            arch: root.archFactor
            seed: root.seed
        }
        materials: PrincipledMaterial {
            baseColor: root.selected ? M.lighten(root.wireColor, 0.14) : root.wireColor
            roughness: root.soldered ? 0.24 : (root.selected ? 0.3 : 0.42)
            metalness: 0.0
            specularAmount: 0.72
            clearcoatAmount: root.soldered ? 0.75 : 0.38
            clearcoatRoughnessAmount: 0.18
            emissiveFactor: root.selected
                             ? M.scaledColorVector(root.wireColor, 0.5 + 0.7 * root.flash)
                             : M.scaledColorVector(root.wireColor, 0.8 * root.flash)
        }
    }

    // Solder beads at both endpoints.
    Repeater3D {
        model: [
            { px: root.x1, py: root.y1, pz: root.z1 },
            { px: root.x2, py: root.y2, pz: root.z2 }
        ]
        delegate: Node {
            required property var modelData
            visible: root.soldered
            position: Qt.vector3d(modelData.px, modelData.py, modelData.pz)
            Model {
                source: "#Sphere"
                scale: {
                    var r = root.beadRadius;
                    return Qt.vector3d(r * 2 / 100, r * 2 / 100, r * 2 / 100);
                }
                castsShadows: false
                receivesShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#cfd5dc"
                    metalness: 0.62
                    roughness: 0.34
                    clearcoatAmount: 0.35
                    clearcoatRoughnessAmount: 0.25
                    emissiveFactor: Qt.vector3d(0.06 + 1.3 * root.flash,
                                                0.07 + 1.35 * root.flash,
                                                0.09 + 1.5 * root.flash)
                }
            }
        }
    }
}
