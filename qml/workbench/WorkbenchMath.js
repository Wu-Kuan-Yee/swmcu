.pragma library

// Shared math, colour and catalog helpers for the 3D workbench.

// ---------------------------------------------------------------------------
// Numbers
// ---------------------------------------------------------------------------

function clamp(v, lo, hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

function lerp(a, b, t) {
    return a + (b - a) * t;
}

function deg2rad(d) {
    return d * Math.PI / 180.0;
}

function rad2deg(r) {
    return r * 180.0 / Math.PI;
}

// Deterministic 32-bit hash for wire shapes and small variations.
function hashString(text) {
    var h = 2166136261;
    for (var i = 0; i < text.length; ++i) {
        h ^= text.charCodeAt(i);
        h = Math.imul(h, 16777619);
    }
    return h >>> 0;
}

// ---------------------------------------------------------------------------
// Colours
// ---------------------------------------------------------------------------

function toRgb(c) {
    if (c === undefined || c === null)
        return { r: 1, g: 1, b: 1, a: 1 };
    if (typeof c === "string") {
        var s = c.trim();
        if (s.charAt(0) === "#")
            s = s.substring(1);
        if (s.length === 3) {
            return {
                r: parseInt(s.charAt(0) + s.charAt(0), 16) / 255,
                g: parseInt(s.charAt(1) + s.charAt(1), 16) / 255,
                b: parseInt(s.charAt(2) + s.charAt(2), 16) / 255,
                a: 1
            };
        }
        if (s.length === 6 || s.length === 8) {
            return {
                r: parseInt(s.substring(0, 2), 16) / 255,
                g: parseInt(s.substring(2, 4), 16) / 255,
                b: parseInt(s.substring(4, 6), 16) / 255,
                a: s.length === 8 ? parseInt(s.substring(6, 8), 16) / 255 : 1
            };
        }
        return { r: 1, g: 1, b: 1, a: 1 };
    }
    if (c && c.r !== undefined)
        return { r: c.r, g: c.g, b: c.b, a: c.a !== undefined ? c.a : 1 };
    return { r: 1, g: 1, b: 1, a: 1 };
}

function pack(r, g, b, a) {
    function byte(v) {
        var n = Math.round(clamp(v, 0, 1) * 255);
        return (n < 16 ? "0" : "") + n.toString(16);
    }
    return "#" + byte(a === undefined ? 1 : a) + byte(r) + byte(g) + byte(b);
}

function withAlpha(c, a) {
    var p = toRgb(c);
    return Qt.rgba(p.r, p.g, p.b, clamp(a, 0, 1));
}

function mixColors(a, b, t) {
    var x = toRgb(a);
    var y = toRgb(b);
    return Qt.rgba(lerp(x.r, y.r, t), lerp(x.g, y.g, t), lerp(x.b, y.b, t),
                   lerp(x.a, y.a, t));
}

function lighten(c, amount) {
    return mixColors(c, "#ffffff", amount);
}

function darken(c, amount) {
    return mixColors(c, "#000000", amount);
}

function rgbVector(c) {
    var p = toRgb(c);
    return Qt.vector3d(p.r, p.g, p.b);
}

function scaledColorVector(c, factor) {
    var p = toRgb(c);
    return Qt.vector3d(p.r * factor, p.g * factor, p.b * factor);
}

// ---------------------------------------------------------------------------
// Physical material palette (theme independent: real parts keep their look)
// ---------------------------------------------------------------------------

var MAT = {
    gold: "#e2b24b",
    goldBright: "#f7d57a",
    goldDark: "#9c7424",
    silver: "#c9ced6",
    steel: "#98a1ac",
    tin: "#b6bec8",
    black: "#11141a",
    charcoal: "#1b2028",
    plastic: "#232932",
    darkPlastic: "#2b323d",
    pcbGreen: "#0d5c3d",
    pcbDark: "#101720",
    pcbNavy: "#132743",
    beige: "#d8c7a1",
    ceramic: "#e3d9c1",
    blue: "#2f6fc4",
    blueDark: "#1e4d8f",
    white: "#eef2f6",
    paper: "#f2efe6"
};

// ---------------------------------------------------------------------------
// Parts
// ---------------------------------------------------------------------------

var LED_COLORS = {
    red: { body: "#ff3b30", glow: "#ff2a17", off: "#5c1512", label: "Red" },
    green: { body: "#34d399", glow: "#1ee07a", off: "#104a2c", label: "Green" },
    blue: { body: "#60a5fa", glow: "#3b82f6", off: "#12284d", label: "Blue" },
    amber: { body: "#fbbf24", glow: "#ff9d0a", off: "#553a0c", label: "Amber" },
    white: { body: "#f8fafc", glow: "#fff4dc", off: "#4a4f57", label: "White" }
};

function ledColor(name) {
    return LED_COLORS[name] || LED_COLORS.red;
}

var SEGMENT_COLORS = {
    red: { lit: "#ff3b30", glow: "#ff2414", dim: "#3a1114" },
    green: { lit: "#34d399", glow: "#17d97a", dim: "#0f3b2a" },
    cyan: { lit: "#22d3ee", glow: "#0bc5e6", dim: "#0d3a44" },
    amber: { lit: "#fbbf24", glow: "#ff9d0a", dim: "#45330d" }
};

function segmentColor(name) {
    return SEGMENT_COLORS[name] || SEGMENT_COLORS.red;
}

var BAND_COLORS = {
    black: "#1b1b1b",
    brown: "#7a4a22",
    red: "#e03131",
    orange: "#f76707",
    yellow: "#f2c037",
    green: "#2f9e44",
    blue: "#2f6fd6",
    violet: "#8b5cf6",
    grey: "#9aa3ad",
    gold: "#d4a017"
};

// Four-band colour code (digit, digit, multiplier, tolerance gold) for the
// resistance values offered by the catalog.
var RESISTOR_BANDS = {
    "220": ["red", "red", "brown", "gold"],
    "330": ["orange", "orange", "brown", "gold"],
    "470": ["yellow", "violet", "brown", "gold"],
    "1000": ["brown", "black", "red", "gold"],
    "4700": ["yellow", "violet", "red", "gold"],
    "10000": ["brown", "black", "orange", "gold"]
};

function resistorBands(value) {
    var key = String(value === undefined || value === null ? "330" : value);
    var names = RESISTOR_BANDS[key] || RESISTOR_BANDS["330"];
    var out = [];
    for (var i = 0; i < names.length; ++i)
        out.push(BAND_COLORS[names[i]] || "#888888");
    return out;
}

// Fallback display names, used only when a catalog name key is missing.
var PART_NAMES = {
    "stm32f103-bluepill": "STM32F103 Blue Pill",
    "gd32vf103-longan": "GD32VF103 Longan Nano",
    "arduino-uno": "Arduino Uno R3",
    "rp2040-pico": "Raspberry Pi Pico",
    "led": "LED",
    "rgb_led": "RGB LED",
    "resistor": "Resistor",
    "button": "Push button",
    "buzzer": "Active buzzer",
    "potentiometer": "Potentiometer",
    "seven_segment": "7-segment display",
    "dc_motor": "DC motor",
    "servo": "Servo motor",
    "ldr": "Photoresistor module",
    "temp_sensor": "Temperature module"
};

function fallbackName(partId) {
    return PART_NAMES[partId] || String(partId || "");
}

// Approximate visual height (cm) of each part's body, used for the invisible
// pick proxy and for framing the camera on selection.
var PART_HEIGHTS = {
    led: 0.92,
    rgb_led: 0.86,
    resistor: 0.42,
    button: 0.6,
    buzzer: 0.74,
    potentiometer: 1.22,
    seven_segment: 0.9,
    dc_motor: 1.3,
    servo: 1.74,
    ldr: 0.5,
    temp_sensor: 0.68
};

function partHeight(kind) {
    return PART_HEIGHTS[kind] !== undefined ? PART_HEIGHTS[kind] : 0.9;
}

// ---------------------------------------------------------------------------
// Wires
// ---------------------------------------------------------------------------

// Stable non-zero seed for a wire, derived from its endpoints so the arc keeps
// its shape while the components are dragged around.
function wireSeed(fromComponent, fromPin, toComponent, toPin) {
    var h = hashString(String(fromComponent) + "|" + String(fromPin) + "|"
                       + String(toComponent) + "|" + String(toPin));
    return (h % 997) + 1;
}

var WIRE_RADIUS = 0.062;

function wireRadius(selected) {
    return selected ? WIRE_RADIUS * 1.28 : WIRE_RADIUS;
}

// ---------------------------------------------------------------------------
// Board / part layout helpers (cm)
// ---------------------------------------------------------------------------

// Built-in Quick 3D primitives are 100 units across, so scale factors convert
// centimetres into primitive units.
function cube(w, h, d) {
    return Qt.vector3d(w / 100, h / 100, d / 100);
}

function sphere(r) {
    return Qt.vector3d(r / 50, r / 50, r / 50);
}

function cylinder(r, h) {
    return Qt.vector3d(r / 50, h / 100, r / 50);
}

function plane(w, d) {
    return Qt.vector3d(w / 100, d / 100, 1);
}
