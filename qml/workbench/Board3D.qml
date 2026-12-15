import QtQuick
import QtQuick3D
import "WorkbenchMath.js" as M

// One MCU development board: textured PCB slab, 3D header strips, MCU, USB
// connector, crystal, passives, reset button, mounting holes, onboard LED and
// pin targets.
Node {
    id: root

    property string componentId: ""
    property string boardId: "stm32f103-bluepill"
    property real posX: 0
    property real posZ: 0
    property real yaw: 0
    property bool selected: false
    property bool onboardLedOn: false
    property string hoverPinKey: ""
    property string startKey: ""
    property real pulse: 0
    property real flash: 0
    property bool reduceMotion: App.reduceMotion
    property bool highQuality: App.quality === "high"
    property var def: Library.board(boardId)

    readonly property real bw: def.width !== undefined ? def.width : 8.6
    readonly property real bd: def.depth !== undefined ? def.depth : 5.4
    readonly property real bt: def.thickness !== undefined ? def.thickness : 0.18
    readonly property real halfW: bw / 2
    readonly property real halfD: bd / 2
    readonly property var pins: def.pins !== undefined ? def.pins : []
    readonly property real rowX: {
        for (var i = 0; i < pins.length; ++i) {
            if (Math.abs(pins[i].x) > 1.0)
                return Math.abs(pins[i].x);
        }
        return halfW - 0.55;
    }
    readonly property real rowZ: {
        var m = 0;
        for (var i = 0; i < pins.length; ++i)
            m = Math.max(m, Math.abs(pins[i].z));
        return m > 0 ? m : 2.5;
    }
    readonly property color accent: Theme.colors.accent
    readonly property color boardAccent: def.accent !== undefined ? def.accent : Theme.colors.accent
    readonly property bool dark: Theme.dark
    readonly property color pcbBase: def.pcbColor !== undefined ? def.pcbColor : "#16336f"

    // Decoration anchors derived from the board size so every board gets a
    // plausible component layout inside its header rows.
    readonly property real chipZ: -0.05
    readonly property real chipW: 1.56
    readonly property real chipH: 0.28
    readonly property real chipTop: bt + chipH
    readonly property real resetX: 0.23 * bw
    readonly property real resetZ: 0.34 * bd
    readonly property real ledX: rowX - 0.85
    readonly property real ledZ: 0.37 * bd
    readonly property real pwrX: -0.3 * bw
    readonly property real pwrZ: -0.34 * bd
    readonly property real xtalX: -0.3 * bw
    readonly property real xtalZ: 0.1 * bd
    readonly property real regX: -0.31 * bw
    readonly property real regZ: 0.36 * bd

    position: Qt.vector3d(posX, 0, posZ)
    eulerRotation: Qt.vector3d(0, yaw, 0)

    // ---- Soft contact shadow -------------------------------------------------
    // A stacked set of translucent dark plates, offset away from the key light,
    // grounds the board on the mat without relying on shadow maps.
    Node {
        Repeater3D {
            model: [
                { ox: 0.1, oz: -0.14, grow: 0.28, a: 0.16 },
                { ox: 0.2, oz: -0.28, grow: 0.7, a: 0.11 },
                { ox: 0.32, oz: -0.44, grow: 1.3, a: 0.07 }
            ]
            delegate: Node {
                required property var modelData
                position: Qt.vector3d(modelData.ox, 0.008, modelData.oz)
                Model {
                    source: "#Cube"
                    position: Qt.vector3d(0, 0, 0)
                    scale: M.cube(root.bw + modelData.grow, 0.01, root.bd + modelData.grow)
                    castsShadows: false
                    receivesShadows: false
                    materials: PrincipledMaterial {
                        baseColor: "#03050a"
                        lighting: PrincipledMaterial.NoLighting
                        alphaMode: PrincipledMaterial.Blend
                        opacity: modelData.a * (root.dark ? 1.0 : 0.72)
                    }
                }
            }
        }
    }

    // ---- Selection underglow -------------------------------------------------
    Node {
        opacity: root.selected ? 1.0 : 0.0
        visible: opacity > 0.001
        Behavior on opacity {
            enabled: !root.reduceMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.02, 0)
            scale: M.cube(root.bw + 0.65, 0.035, root.bd + 0.65)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.accent
                emissiveFactor: M.scaledColorVector(root.accent, 1.7)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.82
            }
        }
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.01, 0)
            scale: M.cube(root.bw + 1.5, 0.025, root.bd + 1.5)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: root.accent
                emissiveFactor: M.scaledColorVector(root.accent, 1.0)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.24
            }
        }
    }

    // ---- PCB slab ------------------------------------------------------------
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, root.bt / 2, 0)
        scale: M.cube(root.bw, root.bt, root.bd)
        pickable: true
        objectName: "comp:" + root.componentId
        castsShadows: true
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColor: M.darken(root.pcbBase, 0.36)
            roughness: 0.54
            metalness: 0.06
            specularAmount: 0.45
        }
    }

    // ---- Textured top face ---------------------------------------------------
    Model {
        source: "#Rectangle"
        position: Qt.vector3d(0, root.bt + 0.006, 0)
        eulerRotation: Qt.vector3d(-90, 0, 0)
        scale: M.plane(root.bw, root.bd)
        pickable: true
        objectName: "comp:" + root.componentId
        castsShadows: false
        receivesShadows: true
        materials: PrincipledMaterial {
            baseColorMap: Texture {
                source: root.def.pcbTexture !== undefined ? root.def.pcbTexture : ""
                generateMipmaps: true
                minFilter: Texture.Linear
                mipFilter: Texture.Linear
                magFilter: Texture.Linear
            }
            baseColor: root.dark ? "#b4bcc9" : "#c4c9d1"
            roughness: 0.48
            metalness: 0.08
            specularAmount: 0.5
        }
    }

    // ---- Header strips -------------------------------------------------------
    Repeater3D {
        model: [-1, 1]
        delegate: Node {
            required property int modelData
            x: modelData * root.rowX
            y: root.bt
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.125, 0)
                scale: M.cube(0.48, 0.25, root.rowZ * 2 + 0.56)
                pickable: true
                objectName: "comp:" + root.componentId
                castsShadows: true
                receivesShadows: true
                materials: PrincipledMaterial {
                    baseColor: "#0c0e12"
                    roughness: 0.46
                    metalness: 0.05
                    specularAmount: 0.7
                }
            }
            // Thin highlight rail along the top of the strip.
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.252, 0)
                scale: M.cube(0.34, 0.012, root.rowZ * 2 + 0.4)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#20242c"
                    roughness: 0.35
                    metalness: 0.2
                }
            }
        }
    }

    // ---- MCU chip ------------------------------------------------------------
    Node {
        position: Qt.vector3d(0, 0, root.chipZ)
        // Chip body.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, root.bt + root.chipH / 2, 0)
            scale: M.cube(root.chipW, root.chipH, root.chipW)
            pickable: true
            objectName: "comp:" + root.componentId
            castsShadows: true
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: "#14171d"
                roughness: 0.36
                metalness: 0.05
                clearcoatAmount: 0.35
                clearcoatRoughnessAmount: 0.3
            }
        }
        // Top label plate.
        Model {
            source: "#Rectangle"
            position: Qt.vector3d(0, root.chipTop + 0.004, 0)
            eulerRotation: Qt.vector3d(-90, 0, 0)
            scale: M.plane(root.chipW - 0.2, root.chipW - 0.5)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColorMap: Texture {
                    sourceItem: Rectangle {
                        width: 320
                        height: 160
                        color: "#15181e"
                        Text {
                            anchors.centerIn: parent
                            text: root.def.mcu !== undefined ? root.def.mcu : "MCU"
                            color: "#c9d2de"
                            font.family: Theme.fontMono
                            font.pixelSize: 34
                            font.bold: true
                            font.letterSpacing: 1
                        }
                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.margins: 10
                            width: 12
                            height: 12
                            radius: 6
                            color: "#e2b24b"
                        }
                    }
                }
                roughness: 0.42
                metalness: 0.0
            }
        }
        // Gull-wing legs: two rows along X.
        Repeater3D {
            model: [-1, 1]
            delegate: Node {
                required property int modelData
                y: root.bt
                z: modelData * (root.chipW / 2 + 0.07)
                Repeater3D {
                    model: 10
                    delegate: Node {
                        required property int modelData
                        x: -0.63 + modelData * 0.14
                        Model {
                            source: "#Cube"
                            position: Qt.vector3d(0, 0.055, 0)
                            scale: M.cube(0.072, 0.05, 0.26)
                            castsShadows: false
                            materials: PrincipledMaterial {
                                baseColor: M.MAT.tin
                                metalness: 0.9
                                roughness: 0.3
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- USB connector at the back edge -------------------------------------
    Node {
        position: Qt.vector3d(0, root.bt + 0.18, -root.halfD - 0.1)
        Model {
            source: "#Cube"
            scale: M.cube(1.18, 0.36, 0.62)
            pickable: true
            objectName: "comp:" + root.componentId
            castsShadows: true
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: "#b3bac3"
                metalness: 0.7
                roughness: 0.34
                clearcoatAmount: 0.2
            }
        }
        // Top seam and shield tabs.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.184, 0)
            scale: M.cube(1.0, 0.012, 0.5)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#8d949e"
                metalness: 0.85
                roughness: 0.35
            }
        }
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0, -0.315)
            scale: M.cube(0.86, 0.2, 0.03)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#171a20"
                roughness: 0.6
                metalness: 0.1
            }
        }
        Repeater3D {
            model: [-0.46, 0.46]
            delegate: Node {
                required property real modelData
                x: modelData
                y: 0.185
                Model {
                    source: "#Cube"
                    scale: M.cube(0.1, 0.03, 0.34)
                    castsShadows: false
                    materials: PrincipledMaterial {
                        baseColor: "#aab1bb"
                        metalness: 0.9
                        roughness: 0.28
                    }
                }
            }
        }
    }

    // ---- Mounting holes at the four corners ---------------------------------
    Repeater3D {
        model: [
            { hx: -1, hz: -1 }, { hx: 1, hz: -1 },
            { hx: -1, hz: 1 }, { hx: 1, hz: 1 }
        ]
        delegate: Node {
            required property var modelData
            x: modelData.hx * (root.halfW - 0.22)
            z: modelData.hz * (root.halfD - 0.22)
            y: root.bt
            // Gold ring.
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.012, 0)
                scale: M.cylinder(0.14, 0.018)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.gold
                    metalness: 0.92
                    roughness: 0.3
                }
            }
            // Dark drill hole.
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.016, 0)
                scale: M.cylinder(0.085, 0.02)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#06080b"
                    roughness: 0.85
                }
            }
        }
    }

    // ---- Crystal and passives ------------------------------------------------
    Node {
        position: Qt.vector3d(root.xtalX, root.bt, root.xtalZ)
        // Base pad.
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.025, 0)
            scale: M.cube(0.74, 0.05, 0.42)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#1d222b"
                roughness: 0.5
            }
        }
        // Metal can lying along X.
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.16, 0)
            eulerRotation: Qt.vector3d(0, 0, 90)
            scale: M.cylinder(0.145, 0.54)
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#c0c6cf"
                metalness: 0.72
                roughness: 0.3
                clearcoatAmount: 0.25
            }
        }
        Repeater3D {
            model: [-0.3, 0.3]
            delegate: Node {
                required property real modelData
                x: modelData
                y: 0.055
                Model {
                    source: "#Cube"
                    scale: M.cube(0.07, 0.03, 0.3)
                    castsShadows: false
                    materials: PrincipledMaterial {
                        baseColor: M.MAT.tin
                        metalness: 0.9
                        roughness: 0.3
                    }
                }
            }
        }
    }
    // Ceramic capacitors near the crystal.
    Repeater3D {
        model: [
            { cx: 0.46, cz: 0.3 }, { cx: -0.44, cz: 0.02 }
        ]
        delegate: Node {
            required property var modelData
            position: Qt.vector3d(root.xtalX + modelData.cx, root.bt, root.xtalZ + modelData.cz)
            Model {
                source: "#Cylinder"
                position: Qt.vector3d(0, 0.075, 0)
                scale: M.cylinder(0.085, 0.15)
                castsShadows: true
                materials: PrincipledMaterial {
                    baseColor: M.MAT.ceramic
                    roughness: 0.35
                    metalness: 0.05
                }
            }
            Model {
                source: "#Cube"
                position: Qt.vector3d(0, 0.02, 0)
                scale: M.cube(0.24, 0.04, 0.2)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: M.MAT.tin
                    metalness: 0.85
                    roughness: 0.35
                }
            }
        }
    }
    // Voltage regulator (SOT-223 style).
    Node {
        position: Qt.vector3d(root.regX, root.bt, root.regZ)
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.09, 0)
            scale: M.cube(0.56, 0.18, 0.44)
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#171b21"
                roughness: 0.42
                metalness: 0.05
            }
        }
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.15, 0)
            scale: M.cube(0.42, 0.12, 0.28)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#20252d"
                roughness: 0.4
            }
        }
        Repeater3D {
            model: [-0.17, 0, 0.17]
            delegate: Node {
                required property real modelData
                x: modelData
                z: -0.28
                Model {
                    source: "#Cube"
                    position: Qt.vector3d(0, 0.035, 0)
                    scale: M.cube(0.09, 0.05, 0.16)
                    castsShadows: false
                    materials: PrincipledMaterial {
                        baseColor: M.MAT.tin
                        metalness: 0.9
                        roughness: 0.3
                    }
                }
            }
        }
    }
    // A few SMD resistors near the front-right corner.
    Repeater3D {
        model: [
            { sx: 0.3, sz: 0.1, rot: 90 }, { sx: 0.34, sz: 0.02, rot: 90 }, { sx: 0.31, sz: -0.12, rot: 0 }
        ]
        delegate: Node {
            required property var modelData
            position: Qt.vector3d(modelData.sx * root.bw, root.bt + 0.055, modelData.sz * root.bd)
            eulerRotation: Qt.vector3d(0, modelData.rot, 0)
            Model {
                source: "#Cube"
                scale: M.cube(0.3, 0.06, 0.16)
                castsShadows: false
                materials: PrincipledMaterial {
                    baseColor: "#0d0f13"
                    roughness: 0.45
                }
            }
            Repeater3D {
                model: [-0.17, 0.17]
                delegate: Node {
                    required property real modelData
                    x: modelData
                    Model {
                        source: "#Cube"
                        scale: M.cube(0.08, 0.065, 0.17)
                        castsShadows: false
                        materials: PrincipledMaterial {
                            baseColor: M.MAT.tin
                            metalness: 0.9
                            roughness: 0.3
                        }
                    }
                }
            }
        }
    }

    // ---- Reset button --------------------------------------------------------
    Node {
        position: Qt.vector3d(root.resetX, root.bt, root.resetZ)
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.075, 0)
            scale: M.cube(0.46, 0.15, 0.46)
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#1a1e25"
                roughness: 0.48
                metalness: 0.1
            }
        }
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 0.18, 0)
            scale: M.cylinder(0.13, 0.1)
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#e8ecf1"
                roughness: 0.35
                metalness: 0.05
            }
        }
    }

    // ---- Power LED (always lit, subtle) --------------------------------------
    Node {
        position: Qt.vector3d(root.pwrX, root.bt, root.pwrZ)
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.045, 0)
            scale: M.cube(0.28, 0.09, 0.2)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#d9d5c8"
                roughness: 0.5
            }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 0.095, 0)
            scale: M.sphere(0.085)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#ff6b5e"
                emissiveFactor: Qt.vector3d(2.2, 0.4, 0.3)
                roughness: 0.25
                clearcoatAmount: 0.6
            }
        }
    }

    // ---- Onboard status LED (bound to the simulated MCU pin) -----------------
    Node {
        id: onboardLed
        position: Qt.vector3d(root.ledX, root.bt, root.ledZ)
        property bool on: root.onboardLedOn
        Model {
            source: "#Cube"
            position: Qt.vector3d(0, 0.04, 0)
            scale: M.cube(0.34, 0.08, 0.24)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: "#d9d5c8"
                roughness: 0.5
            }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 0.1, 0)
            scale: {
                var s = onboardLed.on ? 0.115 : 0.095;
                return M.sphere(s);
            }
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: onboardLed.on ? "#b6ffd9" : "#2b5a48"
                emissiveFactor: onboardLed.on
                                ? M.scaledColorVector(root.boardAccent, 3.4)
                                : Qt.vector3d(0.02, 0.06, 0.04)
                roughness: 0.22
                clearcoatAmount: 0.7
                clearcoatRoughnessAmount: 0.12
            }
        }
        // Soft glow shell around the lit LED.
        Model {
            source: "#Sphere"
            visible: onboardLed.on
            position: Qt.vector3d(0, 0.1, 0)
            scale: M.sphere(0.26)
            castsShadows: false
            materials: PrincipledMaterial {
                baseColor: M.withAlpha(root.boardAccent, 0.4)
                emissiveFactor: M.scaledColorVector(root.boardAccent, 2.4)
                roughness: 0.4
                alphaMode: PrincipledMaterial.Blend
                opacity: 0.34
            }
        }
        PointLight {
            position: Qt.vector3d(0, 0.35, 0)
            color: root.boardAccent
            brightness: onboardLed.on ? 3.2 : 0.0
            constantFade: 1.0
            linearFade: 0.2
            quadraticFade: 1.0
            castsShadow: false
        }
    }

    // ---- Invisible pick proxy below the pin heads -----------------------------
    Model {
        source: "#Cube"
        position: Qt.vector3d(0, 0.21, 0)
        scale: M.cube(root.bw + 0.06, 0.42, root.bd + 0.06)
        visible: false
        pickable: true
        objectName: "comp:" + root.componentId
        materials: PrincipledMaterial { baseColor: "#000000" }
    }

    // ---- Pin targets ---------------------------------------------------------
    PinSet {
        componentId: root.componentId
        pins: root.pins
        hoverKey: root.hoverPinKey
        startKey: root.startKey
        pulse: root.pulse
        accent: root.accent
        pinRadius: 0.115
    }
}
