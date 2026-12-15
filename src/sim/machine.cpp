// SPDX-License-Identifier: MIT
#include "machine.h"

#include "cpu.h"
#include "cpu_arm.h"
#include "cpu_avr.h"
#include "cpu_riscv.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QSet>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace swmcu::model;

namespace swmcu::sim {

namespace {

constexpr uint32_t kStmGpioA = 0x40010800u;
constexpr uint32_t kStmGpioB = 0x40010C00u;
constexpr uint32_t kStmGpioC = 0x40011000u;
constexpr uint32_t kUsart1Base = 0x40013800u;
constexpr uint32_t kAdc1Base = 0x40012400u;
constexpr uint32_t kRccBase = 0x40021000u;
constexpr uint32_t kSysTickBase = 0xE000E010u;
constexpr uint32_t kRpSioBase = 0xD0000000u;
constexpr uint32_t kRpIoBank0 = 0x40014000u;
constexpr uint32_t kRpPadsBank0 = 0x4001C000u;
constexpr uint32_t kRpUart0 = 0x40034000u;
constexpr uint32_t kRpAdcBase = 0x4004C000u;

inline QString pinKey(const QString& comp, const QString& pin)
{
    return comp + QChar(0x1f) + pin;
}

inline uint32_t clamp_u32(double v, uint32_t lo, uint32_t hi)
{
    if (v <= double(lo))
        return lo;
    if (v >= double(hi))
        return hi;
    return uint32_t(v + 0.5);
}

struct Dsu {
    std::vector<int> parent;
    explicit Dsu(int n)
        : parent(size_t(n))
    {
        for (int i = 0; i < n; ++i)
            parent[size_t(i)] = i;
    }
    int find(int x)
    {
        while (parent[size_t(x)] != x) {
            parent[size_t(x)] = parent[size_t(parent[size_t(x)])];
            x = parent[size_t(x)];
        }
        return x;
    }
    void unite(int a, int b)
    {
        a = find(a);
        b = find(b);
        if (a != b)
            parent[size_t(a)] = b;
    }
};

std::unique_ptr<CpuCore> createCore(McuProfile profile)
{
    switch (profile) {
    case McuProfile::Stm32F103:
    case McuProfile::Rp2040:
        return std::make_unique<ArmCpu>();
    case McuProfile::Atmega328P:
        return std::make_unique<AvrCpu>();
    case McuProfile::Gd32vf103:
        return std::make_unique<RiscvCpu>();
    }
    return nullptr;
}

} // namespace

Machine::Machine()
{
    for (int i = 0; i < 30; ++i) {
        m_rpFuncsel[i] = 0x1Fu;
        m_rpPads[i] = 0x56u;
    }
}

Machine::~Machine() = default;

void Machine::systickReset()
{
    m_systickCtrl = 0;
    m_systickLoad = 0;
    m_systickVal = 0;
    m_systickBase = 0;
    m_systickCountFlag = false;
    m_systickFlagBase = 0;
    m_systickFlagValid = false;
}

void Machine::resetPeripherals()
{
    for (auto& g : m_stmGpio) {
        g.crl = 0x44444444u;
        g.crh = 0x44444444u;
        g.odr = 0u;
    }
    for (auto& g : m_gd32Gpio) {
        g.ctl0 = 0x88888888u;
        g.ctl1 = 0x88888888u;
        g.octl = 0u;
    }
    for (auto& p : m_avrPorts) {
        p.ddr = 0;
        p.port = 0;
    }
    m_sioOut = 0;
    m_sioOe = 0;
    for (int i = 0; i < 30; ++i) {
        m_rpFuncsel[i] = 0x1Fu;
        m_rpPads[i] = 0x56u;
    }
    m_uartCtrl = 0;
    systickReset();
    m_serialOut.clear();
    m_rxQueue.clear();
    m_stmAdcSr = 0;
    m_stmAdcCr2 = 0;
    m_stmAdcSqr3 = 0;
    m_stmAdcDr = 0;
    m_rpAdcCs = 0;
    m_rpAdcResult = 0;
    m_avrAdcMux = 0;
    m_avrAdcCsra = 0;
    m_avrAdcData = 0;
    m_shortCircuit = false;
    m_netsDirty = true;
}

bool Machine::decodeCircuit(const QJsonObject& project, QString* error)
{
    m_components.clear();
    m_wires.clear();
    m_boardCompId = QStringLiteral("mcu");

    bool boardSeen = false;
    const QJsonArray comps = project.value(QStringLiteral("components")).toArray();
    for (const QJsonValue& value : comps) {
        const QJsonObject obj = value.toObject();
        Component c;
        c.id = obj.value(QStringLiteral("id")).toString();
        c.partId = obj.value(QStringLiteral("partId")).toString();
        c.isBoard = obj.value(QStringLiteral("board")).toBool(false) || c.partId == m_boardId;
        c.x = obj.value(QStringLiteral("x")).toDouble(0.0);
        c.z = obj.value(QStringLiteral("z")).toDouble(0.0);
        c.rotation = obj.value(QStringLiteral("rotation")).toDouble(0.0);
        if (c.id.isEmpty())
            continue;
        if (c.isBoard) {
            if (boardSeen)
                continue;
            c.isBoard = true;
            c.part = nullptr;
            c.partId = m_boardId;
            m_boardCompId = c.id;
            boardSeen = true;
        } else {
            c.part = Catalog::instance().part(c.partId);
            if (!c.part) {
                if (error && error->isEmpty())
                    *error = QStringLiteral("unknown component type: %1").arg(c.partId);
                continue;
            }
            c.props = defaultProperties(*c.part);
        }
        const QJsonObject props = obj.value(QStringLiteral("props")).toObject();
        for (auto it = props.begin(); it != props.end(); ++it)
            c.props.insert(it.key(), it.value().toVariant());
        m_components.append(c);
    }

    if (!boardSeen) {
        Component c;
        c.id = QStringLiteral("mcu");
        c.partId = m_boardId;
        c.isBoard = true;
        m_boardCompId = c.id;
        m_components.prepend(c);
    }

    const QJsonArray wires = project.value(QStringLiteral("wires")).toArray();
    QSet<QString> seenPairs;
    int wireNo = 0;
    for (const QJsonValue& value : wires) {
        const QJsonObject obj = value.toObject();
        Wire w;
        w.id = obj.value(QStringLiteral("id")).toString();
        if (w.id.isEmpty())
            w.id = QStringLiteral("w%1").arg(++wireNo);
        w.fromComp = obj.value(QStringLiteral("fromComponent")).toString();
        w.fromPin = obj.value(QStringLiteral("fromPin")).toString();
        w.toComp = obj.value(QStringLiteral("toComponent")).toString();
        w.toPin = obj.value(QStringLiteral("toPin")).toString();
        w.color = obj.value(QStringLiteral("color")).toString(QStringLiteral("#ef4444"));
        w.soldered = obj.value(QStringLiteral("soldered")).toBool(false);
        if (w.fromComp.isEmpty() || w.fromPin.isEmpty() || w.toComp.isEmpty() || w.toPin.isEmpty())
            continue;
        if (w.fromComp == w.toComp && w.fromPin == w.toPin)
            continue;
        const QString a = pinKey(w.fromComp, w.fromPin);
        const QString b = pinKey(w.toComp, w.toPin);
        const QString key = a < b ? a + QChar(0x1e) + b : b + QChar(0x1e) + a;
        if (seenPairs.contains(key))
            continue;
        seenPairs.insert(key);
        m_wires.append(w);
    }
    return true;
}

void Machine::rebuildNets()
{
    m_pinNode.clear();
    m_boardPins.clear();
    m_boardPinIndex.clear();
    m_devices.clear();
    m_resistorEdges.clear();

    int nextNode = 0;
    for (const Component& c : m_components) {
        if (c.isBoard) {
            if (!m_board)
                continue;
            for (const PinDef& pin : m_board->pins) {
                BoardPinRuntime rt;
                rt.def = &pin;
                rt.node = nextNode;
                rt.level = 0;
                rt.group = -1;
                const int index = int(m_boardPins.size());
                m_boardPins.append(rt);
                m_boardPinIndex.insert(pin.id, index);
                m_pinNode.insert(pinKey(c.id, pin.id), nextNode);
                ++nextNode;
            }
        } else if (c.part) {
            for (const PinDef& pin : c.part->pins) {
                m_pinNode.insert(pinKey(c.id, pin.id), nextNode);
                ++nextNode;
            }
        }
    }

    Dsu dsu(nextNode);
    for (const Wire& w : m_wires) {
        const int a = m_pinNode.value(pinKey(w.fromComp, w.fromPin), -1);
        const int b = m_pinNode.value(pinKey(w.toComp, w.toPin), -1);
        if (a >= 0 && b >= 0)
            dsu.unite(a, b);
    }

    QHash<int, int> rootToGroup;
    m_nodeGroup.resize(nextNode);
    int groups = 0;
    for (int i = 0; i < nextNode; ++i) {
        const int root = dsu.find(i);
        auto it = rootToGroup.find(root);
        if (it == rootToGroup.end()) {
            rootToGroup.insert(root, groups);
            m_nodeGroup[i] = groups;
            ++groups;
        } else {
            m_nodeGroup[i] = it.value();
        }
    }
    m_groupCount = groups;

    for (BoardPinRuntime& rt : m_boardPins)
        rt.group = groupAt(rt.node);

    for (const Component& c : m_components) {
        if (c.isBoard || !c.part)
            continue;
        Device d;
        d.compId = c.id;
        d.partId = c.partId;
        d.part = c.part;
        d.kind = c.part->kind;
        d.props = c.props;
        for (const PinDef& pin : c.part->pins) {
            const int node = m_pinNode.value(pinKey(c.id, pin.id), -1);
            if (node >= 0)
                d.pinNodes.insert(pin.id, node);
        }
        if (d.kind == PartKind::Resistor) {
            const int ga = groupAt(d.pinNodes.value(QStringLiteral("A"), -1));
            const int gb = groupAt(d.pinNodes.value(QStringLiteral("B"), -1));
            if (ga >= 0 && gb >= 0)
                m_resistorEdges.append(qMakePair(ga, gb));
        }
        m_devices.append(d);
    }

    m_edgeSamples = QVector<EdgeSample>(m_boardPins.size());
    m_netsDirty = true;
}

void Machine::rebuildTraces()
{
    m_traceSpecs.clear();
    m_traceSamples.clear();

    // Resistor adjacency for probing through current-limiting resistors.
    QHash<int, QVector<int>> adj;
    for (const auto& e : m_resistorEdges) {
        adj[e.first].append(e.second);
        adj[e.second].append(e.first);
    }

    auto reachable = [&](int start) {
        QSet<int> seen;
        QVector<int> stack;
        if (start >= 0) {
            stack.append(start);
            seen.insert(start);
        }
        while (!stack.isEmpty()) {
            const int g = stack.takeLast();
            for (int n : adj.value(g)) {
                if (!seen.contains(n)) {
                    seen.insert(n);
                    stack.append(n);
                }
            }
        }
        return seen;
    };

    auto addProbe = [&](const Device& d, const QString& probePin, const QString& kind) {
        if (m_traceSpecs.size() >= 8)
            return;
        const int startNode = d.pinNodes.value(probePin, -1);
        const int startGroup = groupAt(startNode);
        if (startGroup < 0)
            return;
        const QSet<int> reach = reachable(startGroup);
        int pinIndex = -1;
        for (int i = 0; i < m_boardPins.size(); ++i) {
            const auto& rt = m_boardPins.at(i);
            if (!rt.def || rt.def->kind == QLatin1String("power") || rt.def->kind == QLatin1String("special"))
                continue;
            if (rt.group >= 0 && reach.contains(rt.group)) {
                pinIndex = i;
                break;
            }
        }
        if (pinIndex < 0)
            return;
        for (const auto& existing : m_traceSpecs) {
            if (existing.pinIndex == pinIndex && existing.kind == kind)
                return;
        }
        TraceSpec spec;
        spec.pinIndex = pinIndex;
        spec.componentId = d.compId;
        spec.partId = d.partId;
        spec.kind = kind;
        m_traceSpecs.append(spec);
        m_traceSamples.append(QVector<float>(kTraceLength, 0.0f));
    };

    for (const Device& d : m_devices) {
        switch (d.kind) {
        case PartKind::Led:
            addProbe(d, QStringLiteral("A"), QStringLiteral("digital"));
            break;
        case PartKind::RgbLed:
            addProbe(d, QStringLiteral("R"), QStringLiteral("digital"));
            addProbe(d, QStringLiteral("G"), QStringLiteral("digital"));
            addProbe(d, QStringLiteral("B"), QStringLiteral("digital"));
            break;
        case PartKind::Button:
            addProbe(d, QStringLiteral("A"), QStringLiteral("digital"));
            break;
        case PartKind::Buzzer:
            addProbe(d, QStringLiteral("+"), QStringLiteral("digital"));
            break;
        case PartKind::DcMotor:
            addProbe(d, QStringLiteral("+"), QStringLiteral("digital"));
            break;
        case PartKind::Potentiometer:
        case PartKind::Photoresistor:
        case PartKind::TemperatureSensor:
            addProbe(d, QStringLiteral("SIG"), QStringLiteral("analog"));
            break;
        case PartKind::SevenSegment:
            addProbe(d, QStringLiteral("a"), QStringLiteral("digital"));
            break;
        case PartKind::Servo:
            addProbe(d, QStringLiteral("SIG"), QStringLiteral("digital"));
            break;
        case PartKind::Resistor:
            break;
        }
    }
}

bool Machine::configure(const QJsonObject& project, const FirmwareImage* firmware, QString* error)
{
    if (error)
        error->clear();
    const QString boardId = project.value(QStringLiteral("board")).toString();
    const BoardDef* board = Catalog::instance().board(boardId);
    if (!board) {
        if (error)
            *error = QStringLiteral("unknown board: %1").arg(boardId);
        return false;
    }
    m_board = board;
    m_boardId = board->id;
    m_core = createCore(board->profile);
    if (!m_core) {
        if (error)
            *error = QStringLiteral("no CPU core for board %1").arg(boardId);
        return false;
    }
    m_flash = QByteArray(int(board->flashSize), '\xFF');
    m_sram = QByteArray(int(board->sramSize), '\0');
    m_hasFirmware = false;
    m_firmwareName.clear();
    m_firmwareSize = 0;
    m_flashUsed = 0;
    m_cycles = 0;
    m_lastAccessCycles = 0;
    m_pressedButtons.clear();
    resetPeripherals();
    if (!decodeCircuit(project, error))
        return false;
    rebuildNets();
    rebuildTraces();

    if (firmware && firmware->valid) {
        if (!loadFirmware(*firmware, error))
            return false;
    } else {
        reset();
    }
    return true;
}

bool Machine::applyCircuit(const QJsonObject& project)
{
    if (!m_board)
        return false;
    if (project.value(QStringLiteral("board")).toString() != m_boardId)
        return false;
    if (!decodeCircuit(project, nullptr))
        return false;
    rebuildNets();
    QSet<QString> validButtons;
    for (const Device& d : m_devices) {
        if (d.kind == PartKind::Button)
            validButtons.insert(d.compId);
    }
    m_pressedButtons.intersect(validButtons);
    rebuildTraces();
    solveNets(m_cycles, false);
    return true;
}

bool Machine::loadFirmware(const FirmwareImage& image, QString* error)
{
    if (error)
        error->clear();
    if (!m_board || !m_core) {
        if (error)
            *error = QStringLiteral("machine is not configured");
        return false;
    }
    if (!image.valid || image.segments.isEmpty()) {
        if (error)
            *error = QStringLiteral("invalid firmware image");
        return false;
    }
    const uint64_t lo = m_board->flashBase;
    const uint64_t hi = uint64_t(m_board->flashBase) + uint64_t(m_board->flashSize);
    for (const auto& seg : image.segments) {
        const uint64_t start = seg.address;
        const uint64_t end = start + uint64_t(seg.data.size());
        if (start < lo || end > hi) {
            if (error)
                *error = QStringLiteral("firmware segment 0x%1-0x%2 outside flash 0x%3-0x%4")
                             .arg(start, 0, 16)
                             .arg(end, 0, 16)
                             .arg(lo, 0, 16)
                             .arg(hi, 0, 16);
            return false;
        }
    }
    std::fill(m_flash.begin(), m_flash.end(), char(0xFF));
    m_flashUsed = 0;
    for (const auto& seg : image.segments) {
        const qsizetype off = qsizetype(seg.address - m_board->flashBase);
        if (off < 0 || off + seg.data.size() > m_flash.size())
            continue;
        std::memcpy(m_flash.data() + off, seg.data.constData(), size_t(seg.data.size()));
        m_flashUsed += uint32_t(seg.data.size());
    }
    m_hasFirmware = true;
    m_firmwareName = image.fileName;
    m_firmwareSize = image.totalBytes();
    reset();
    return true;
}

void Machine::reset()
{
    ++m_resetEpoch;
    if (!m_sram.isEmpty())
        std::fill(m_sram.begin(), m_sram.end(), '\0');
    resetPeripherals();
    m_pressedButtons.clear();
    m_cycles = 0;
    m_lastAccessCycles = 0;
    m_edgeSamples = QVector<EdgeSample>(m_boardPins.size());
    for (auto& d : m_devices) {
        d.on = false;
        d.pressed = false;
        d.r = d.g = d.b = false;
        d.segments = 0;
        d.value = 0.0;
        d.voltage = 0.0;
        d.angle = 90.0;
        d.speed = 0.0;
    }
    for (auto& samples : m_traceSamples)
        samples.fill(0.0f);
    if (m_hasFirmware && m_core) {
        m_core->reset(*this);
        m_lastAccessCycles = 0;
        solveNets(0, false);
    } else {
        m_shortCircuit = false;
        m_deviceStates.clear();
        for (auto& rt : m_boardPins) {
            rt.level = 0;
            rt.voltage = 0.0;
            rt.analog = false;
        }
        m_onboardLedOn = false;
    }
}

uint32_t Machine::bootAddress() const
{
    if (!m_board)
        return 0;
    if (m_board->profile == McuProfile::Atmega328P)
        return 0;
    return m_board->flashBase;
}

bool Machine::inFlash(uint32_t addr, uint32_t len) const
{
    if (!m_board)
        return false;
    const uint64_t a = addr;
    const uint64_t e = a + len;
    const uint64_t lo = m_board->flashBase;
    const uint64_t hi = lo + uint64_t(m_board->flashSize);
    return a >= lo && e <= hi;
}

bool Machine::inSram(uint32_t addr, uint32_t len) const
{
    if (!m_board)
        return false;
    const uint64_t a = addr;
    const uint64_t e = a + len;
    const uint64_t lo = m_board->sramBase;
    const uint64_t hi = lo + uint64_t(m_board->sramSize);
    return a >= lo && e <= hi;
}

uint8_t Machine::flashByte(uint32_t addr) const
{
    if (!inFlash(addr, 1))
        return 0;
    return uint8_t(m_flash.at(qsizetype(addr - m_board->flashBase)));
}

uint8_t Machine::sramByte(uint32_t addr) const
{
    if (!inSram(addr, 1))
        return 0;
    return uint8_t(m_sram.at(qsizetype(addr - m_board->sramBase)));
}

void Machine::writeSramByte(uint32_t addr, uint8_t value)
{
    if (inSram(addr, 1))
        m_sram[qsizetype(addr - m_board->sramBase)] = char(value);
}

uint16_t Machine::readProgram16(uint32_t byteAddress)
{
    if (!m_board)
        return 0;
    if (m_board->profile == McuProfile::Atmega328P) {
        if (byteAddress + 1 >= uint32_t(m_flash.size()))
            return 0;
        return uint16_t(uint8_t(m_flash.at(qsizetype(byteAddress)))
                        | (uint16_t(uint8_t(m_flash.at(qsizetype(byteAddress + 1)))) << 8));
    }
    if (inFlash(byteAddress, 2)) {
        const uint8_t lo = flashByte(byteAddress);
        const uint8_t hi = flashByte(byteAddress + 1);
        return uint16_t(lo | (uint16_t(hi) << 8));
    }
    if (inSram(byteAddress, 2)) {
        return uint16_t(sramByte(byteAddress) | (uint16_t(sramByte(byteAddress + 1)) << 8));
    }
    return 0;
}

uint8_t Machine::readProgram8(uint32_t byteAddress)
{
    if (!m_board)
        return 0;
    if (m_board->profile == McuProfile::Atmega328P) {
        if (byteAddress >= uint32_t(m_flash.size()))
            return 0;
        return uint8_t(m_flash.at(qsizetype(byteAddress)));
    }
    if (inFlash(byteAddress, 1))
        return flashByte(byteAddress);
    if (inSram(byteAddress, 1))
        return sramByte(byteAddress);
    return 0;
}

bool Machine::isExecutable(uint32_t byteAddress) const
{
    if (!m_board)
        return false;
    if (m_board->profile == McuProfile::Atmega328P)
        return byteAddress < m_board->flashSize;
    return inFlash(byteAddress) || inSram(byteAddress);
}

bool Machine::isFaulted() const
{
    return m_hasFirmware && m_core && m_core->faulted();
}

QString Machine::faultMessage() const
{
    if (!m_hasFirmware || !m_core)
        return {};
    return m_core->faultMessage();
}

uint64_t Machine::simTimeUs() const
{
    if (!m_board || m_board->clockHz == 0)
        return 0;
    const uint64_t hz = m_board->clockHz;
    return (m_cycles / hz) * 1000000ull + ((m_cycles % hz) * 1000000ull) / hz;
}

uint32_t Machine::pc() const
{
    return m_core ? m_core->pc() : 0;
}

QVariantMap Machine::cpuState() const
{
    if (!m_core)
        return {};
    QVariantMap map = m_core->debugState();
    map.insert(QStringLiteral("faulted"), m_core->faulted());
    map.insert(QStringLiteral("halted"), m_core->halted());
    map.insert(QStringLiteral("faultMessage"), m_core->faultMessage());
    return map;
}

bool Machine::hasButton(const QString& componentId) const
{
    for (const Device& d : m_devices) {
        if (d.compId == componentId && d.kind == PartKind::Button)
            return true;
    }
    return false;
}

QByteArray Machine::takeSerial()
{
    QByteArray out;
    out.swap(m_serialOut);
    return out;
}

int Machine::boardPinIndex(const QString& pinId) const
{
    return m_boardPinIndex.value(pinId, -1);
}

void Machine::setButtonPressed(const QString& componentId, bool pressed)
{
    bool isButton = false;
    for (const Device& d : m_devices) {
        if (d.compId == componentId && d.kind == PartKind::Button) {
            isButton = true;
            break;
        }
    }
    if (!isButton)
        return;
    if (pressed)
        m_pressedButtons.insert(componentId);
    else
        m_pressedButtons.remove(componentId);
    m_netsDirty = true;
    if (m_board)
        solveNets(m_cycles, true);
}

void Machine::feedSerial(const QByteArray& bytes)
{
    m_rxQueue.append(bytes);
    if (m_rxQueue.size() > 16 * 1024)
        m_rxQueue.remove(0, m_rxQueue.size() - 16 * 1024);
}

void Machine::uartTx(uint8_t byte)
{
    if (byte == 0)
        return;
    m_serialOut.append(char(byte));
    if (m_serialOut.size() > 256 * 1024)
        m_serialOut.remove(0, m_serialOut.size() - 128 * 1024);
}

uint8_t Machine::uartRx()
{
    if (m_rxQueue.isEmpty())
        return 0;
    const uint8_t byte = uint8_t(m_rxQueue.at(0));
    m_rxQueue.remove(0, 1);
    return byte;
}

// ---- SysTick -------------------------------------------------------------

uint32_t Machine::systickRead(uint32_t offset, uint64_t cycles)
{
    switch (offset) {
    case 0x00: {
        uint32_t ctrl = m_systickCtrl;
        if (m_systickCtrl & 1u) {
            const uint64_t period = uint64_t(m_systickLoad & 0xFFFFFFu) + 1ull;
            const uint64_t elapsed = cycles >= m_systickBase ? cycles - m_systickBase : 0;
            if (elapsed >= period) {
                ctrl |= (1u << 16);
                m_systickBase = cycles;
            }
        }
        return ctrl;
    }
    case 0x04:
        return m_systickLoad & 0xFFFFFFu;
    case 0x08: {
        if (!(m_systickCtrl & 1u))
            return m_systickVal & 0xFFFFFFu;
        const uint64_t period = uint64_t(m_systickLoad & 0xFFFFFFu) + 1ull;
        const uint64_t elapsed = cycles >= m_systickBase ? cycles - m_systickBase : 0;
        const uint64_t rem = period - (elapsed % period);
        return uint32_t(rem & 0xFFFFFFu);
    }
    case 0x0C:
        return 0x00000000u;
    default:
        return 0;
    }
}

void Machine::systickWrite(uint32_t offset, uint32_t value, uint64_t cycles)
{
    switch (offset) {
    case 0x00: {
        const bool wasEnabled = (m_systickCtrl & 1u) != 0;
        m_systickCtrl = value & 0x7u;
        const bool nowEnabled = (m_systickCtrl & 1u) != 0;
        if (!wasEnabled && nowEnabled)
            m_systickBase = cycles;
        break;
    }
    case 0x04:
        m_systickLoad = value & 0xFFFFFFu;
        break;
    case 0x08:
        m_systickVal = value & 0xFFFFFFu;
        m_systickBase = cycles;
        break;
    default:
        break;
    }
}

// ---- USART / GPIO register helpers --------------------------------------

bool Machine::gpioOutput(uint32_t port, uint32_t bit, bool& driveHigh, bool& driveLow, bool& pullHigh,
                         bool& pullLow) const
{
    driveHigh = driveLow = pullHigh = pullLow = false;
    if (!m_board || port > 2 || bit > 15)
        return false;
    if (m_board->profile == McuProfile::Stm32F103) {
        const StmGpio& g = m_stmGpio[port];
        const uint32_t nibble = (bit < 8 ? (g.crl >> (bit * 4)) : (g.crh >> ((bit - 8) * 4))) & 0xFu;
        const uint32_t mode = nibble & 0x3u;
        const uint32_t cnf = (nibble >> 2) & 0x3u;
        const bool odr = (g.odr >> bit) & 1u;
        if (mode == 0) {
            if (cnf == 2) {
                if (odr)
                    pullHigh = true;
                else
                    pullLow = true;
            }
        } else {
            if (cnf == 0) {
                if (odr)
                    driveHigh = true;
                else
                    driveLow = true;
            } else if (cnf == 1) {
                if (!odr)
                    driveLow = true;
            }
        }
        return true;
    }
    if (m_board->profile == McuProfile::Gd32vf103) {
        const Gd32Gpio& g = m_gd32Gpio[port];
        const uint32_t nibble = (bit < 8 ? (g.ctl0 >> (bit * 4)) : (g.ctl1 >> ((bit - 8) * 4))) & 0xFu;
        const uint32_t mode = nibble & 0x3u;
        const uint32_t ctl = (nibble >> 2) & 0x3u;
        const bool octl = (g.octl >> bit) & 1u;
        if (mode == 0) {
            if (ctl >= 2) {
                if (octl)
                    pullHigh = true;
                else
                    pullLow = true;
            }
        } else {
            if (ctl == 0) {
                if (octl)
                    driveHigh = true;
                else
                    driveLow = true;
            } else if (ctl == 1) {
                if (!octl)
                    driveLow = true;
            }
        }
        return true;
    }
    return false;
}

bool Machine::sioOutput(uint32_t gpio, bool& driveHigh, bool& driveLow, bool& pullHigh, bool& pullLow) const
{
    driveHigh = driveLow = pullHigh = pullLow = false;
    if (gpio >= 30)
        return false;
    const uint32_t funcsel = m_rpFuncsel[gpio] & 0x1Fu;
    const uint32_t pad = m_rpPads[gpio];
    const bool outBit = (m_sioOut >> gpio) & 1u;
    const bool oe = (m_sioOe >> gpio) & 1u;
    if (oe && funcsel == 5u) {
        if (pad & (1u << 7)) { // open drain
            if (!outBit)
                driveLow = true;
        } else {
            if (outBit)
                driveHigh = true;
            else
                driveLow = true;
        }
    } else {
        if (pad & (1u << 3))
            pullHigh = true;
        if (pad & (1u << 2))
            pullLow = true;
    }
    return true;
}

bool Machine::avrOutput(uint32_t port, uint32_t bit, bool& driveHigh, bool& driveLow, bool& pullHigh,
                        bool& pullLow) const
{
    driveHigh = driveLow = pullHigh = pullLow = false;
    if (port > 3 || bit > 7)
        return false;
    const AvrPort& p = m_avrPorts[port];
    const bool ddr = (p.ddr >> bit) & 1u;
    const bool out = (p.port >> bit) & 1u;
    if (ddr) {
        if (out)
            driveHigh = true;
        else
            driveLow = true;
    } else if (out) {
        pullHigh = true;
    }
    return true;
}

uint32_t Machine::gpioReadRegister(uint32_t base, uint32_t offset, uint64_t cycles) const
{
    if (!m_board)
        return 0;
    const int port = int((base - kStmGpioA) / 0x400u);
    if (port < 0 || port > 2)
        return 0;
    if (m_board->profile == McuProfile::Stm32F103) {
        switch (offset) {
        case 0x00:
            return m_stmGpio[port].crl;
        case 0x04:
            return m_stmGpio[port].crh;
        case 0x08: {
            if (m_netsDirty)
                const_cast<Machine*>(this)->solveNets(cycles, false);
            uint32_t bits = 0;
            for (const auto& rt : m_boardPins) {
                if (rt.def && rt.def->port == port && rt.def->bit >= 0 && rt.def->bit < 16 && rt.level)
                    bits |= (1u << rt.def->bit);
            }
            return bits;
        }
        case 0x0C:
            return m_stmGpio[port].odr;
        default:
            return 0;
        }
    }
    if (m_board->profile == McuProfile::Gd32vf103) {
        switch (offset) {
        case 0x00:
            return m_gd32Gpio[port].ctl0;
        case 0x04:
            return m_gd32Gpio[port].ctl1;
        case 0x08: {
            if (m_netsDirty)
                const_cast<Machine*>(this)->solveNets(cycles, false);
            uint32_t bits = 0;
            for (const auto& rt : m_boardPins) {
                if (rt.def && rt.def->port == port && rt.def->bit >= 0 && rt.def->bit < 16 && rt.level)
                    bits |= (1u << rt.def->bit);
            }
            return bits;
        }
        case 0x0C:
            return m_gd32Gpio[port].octl;
        default:
            return 0;
        }
    }
    return 0;
}

void Machine::gpioWriteRegister(uint32_t base, uint32_t offset, uint32_t value, uint64_t cycles)
{
    if (!m_board)
        return;
    const int port = int((base - kStmGpioA) / 0x400u);
    if (port < 0 || port > 2)
        return;
    if (m_board->profile == McuProfile::Stm32F103) {
        StmGpio& g = m_stmGpio[port];
        switch (offset) {
        case 0x00:
            g.crl = value;
            break;
        case 0x04:
            g.crh = value;
            break;
        case 0x0C:
            g.odr = value & 0xFFFFu;
            break;
        case 0x10:
            g.odr = (g.odr | (value & 0xFFFFu)) & ~((value >> 16) & 0xFFFFu);
            break;
        case 0x14:
            g.odr &= ~(value & 0xFFFFu);
            break;
        default:
            return;
        }
    } else if (m_board->profile == McuProfile::Gd32vf103) {
        Gd32Gpio& g = m_gd32Gpio[port];
        switch (offset) {
        case 0x00:
            g.ctl0 = value;
            break;
        case 0x04:
            g.ctl1 = value;
            break;
        case 0x0C:
            g.octl = value & 0xFFFFu;
            break;
        case 0x10:
            g.octl |= (value & 0xFFFFu);
            break;
        case 0x14:
            g.octl &= ~(value & 0xFFFFu);
            break;
        default:
            return;
        }
    } else {
        return;
    }
    m_netsDirty = true;
    solveNets(cycles, true);
}

void Machine::sioWriteRegister(uint32_t offset, uint32_t value, uint64_t cycles)
{
    switch (offset) {
    case 0x10:
        m_sioOut = value & 0x3FFFFFFFu;
        break;
    case 0x14:
        m_sioOut |= (value & 0x3FFFFFFFu);
        break;
    case 0x18:
        m_sioOut &= ~(value & 0x3FFFFFFFu);
        break;
    case 0x1C:
        m_sioOut ^= (value & 0x3FFFFFFFu);
        break;
    case 0x20:
        m_sioOe = value & 0x3FFFFFFFu;
        break;
    case 0x24:
        m_sioOe |= (value & 0x3FFFFFFFu);
        break;
    case 0x28:
        m_sioOe &= ~(value & 0x3FFFFFFFu);
        break;
    case 0x2C:
        m_sioOe ^= (value & 0x3FFFFFFFu);
        break;
    default:
        return;
    }
    m_netsDirty = true;
    solveNets(cycles, true);
}

void Machine::avrWritePort(uint32_t port, uint32_t which, uint8_t value, uint64_t cycles)
{
    if (port > 3)
        return;
    if (which == 0)
        m_avrPorts[port].ddr = value;
    else
        m_avrPorts[port].port = value;
    m_netsDirty = true;
    solveNets(cycles, true);
}

uint32_t Machine::peripheralRead32(uint32_t addr, uint64_t cycles)
{
    if (!m_board)
        return 0;
    if (addr >= kSysTickBase && addr < kSysTickBase + 0x10)
        return systickRead(addr - kSysTickBase, cycles);

    switch (m_board->profile) {
    case McuProfile::Stm32F103:
        if (addr >= kStmGpioA && addr < kStmGpioA + 0x400)
            return gpioReadRegister(kStmGpioA, addr - kStmGpioA, cycles);
        if (addr >= kStmGpioB && addr < kStmGpioB + 0x400)
            return gpioReadRegister(kStmGpioB, addr - kStmGpioB, cycles);
        if (addr >= kStmGpioC && addr < kStmGpioC + 0x400)
            return gpioReadRegister(kStmGpioC, addr - kStmGpioC, cycles);
        if (addr >= kUsart1Base && addr < kUsart1Base + 0x400) {
            switch (addr - kUsart1Base) {
            case 0x00:
                return 0xC0u | (uartRxReady() ? 0x20u : 0u); // TXE | TC | RXNE
            case 0x04:
                return uartRxReady() ? uartRx() : 0u;
            case 0x08:
                return 0;
            case 0x0C:
                return m_uartCtrl;
            default:
                return 0;
            }
        }
        if (addr >= kAdc1Base && addr < kAdc1Base + 0x400) {
            switch (addr - kAdc1Base) {
            case 0x00:
                return m_stmAdcSr;
            case 0x08:
                return m_stmAdcCr2;
            case 0x34:
                return m_stmAdcSqr3;
            case 0x4C: {
                const uint32_t v = m_stmAdcDr;
                m_stmAdcSr &= ~0x2u;
                return v;
            }
            default:
                return 0;
            }
        }
        return 0;

    case McuProfile::Gd32vf103:
        if (addr >= kStmGpioA && addr < kStmGpioA + 0x400)
            return gpioReadRegister(kStmGpioA, addr - kStmGpioA, cycles);
        if (addr >= kStmGpioB && addr < kStmGpioB + 0x400)
            return gpioReadRegister(kStmGpioB, addr - kStmGpioB, cycles);
        if (addr >= kStmGpioC && addr < kStmGpioC + 0x400)
            return gpioReadRegister(kStmGpioC, addr - kStmGpioC, cycles);
        if (addr >= kUsart1Base && addr < kUsart1Base + 0x400) {
            switch (addr - kUsart1Base) {
            case 0x00:
                return 0xC0u | (uartRxReady() ? 0x20u : 0u); // TBE | TC | RBNE
            case 0x04:
                return uartRxReady() ? uartRx() : 0u;
            case 0x0C:
                return m_uartCtrl;
            default:
                return 0;
            }
        }
        return 0;

    case McuProfile::Rp2040:
        if (addr >= kRpSioBase && addr < kRpSioBase + 0x100) {
            switch (addr - kRpSioBase) {
            case 0x04: {
                if (m_netsDirty)
                    const_cast<Machine*>(this)->solveNets(cycles, false);
                uint32_t bits = 0;
                for (const auto& rt : m_boardPins) {
                    if (rt.def && rt.def->gpio >= 0 && rt.def->gpio < 30 && rt.level)
                        bits |= (1u << rt.def->gpio);
                }
                return bits;
            }
            case 0x10:
                return m_sioOut;
            case 0x20:
                return m_sioOe;
            default:
                return 0;
            }
        }
        if (addr >= kRpIoBank0 && addr < kRpIoBank0 + 0x400) {
            const uint32_t off = addr - kRpIoBank0;
            for (uint32_t x = 0; x < 30; ++x) {
                if (off == 0x04u + 8u * x)
                    return m_rpFuncsel[x];
            }
            return 0;
        }
        if (addr >= kRpPadsBank0 && addr < kRpPadsBank0 + 0x200) {
            const uint32_t off = addr - kRpPadsBank0;
            if (off >= 0x04) {
                const uint32_t x = (off - 0x04) / 4;
                if (x < 30 && (off - 0x04) % 4 == 0)
                    return m_rpPads[x];
            }
            return 0;
        }
        if (addr >= kRpUart0 && addr < kRpUart0 + 0x400) {
            switch (addr - kRpUart0) {
            case 0x00:
                return uartRxReady() ? uartRx() : 0u;
            case 0x18:
                return (uartRxReady() ? 0u : (1u << 4)); // TXFF=0, RXFE, BUSY=0
            case 0x30:
                return m_uartCtrl;
            default:
                return 0;
            }
        }
        if (addr >= kRpAdcBase && addr < kRpAdcBase + 0x100) {
            switch (addr - kRpAdcBase) {
            case 0x00:
                return m_rpAdcCs;
            case 0x04:
                return m_rpAdcResult;
            default:
                return 0;
            }
        }
        return 0;

    case McuProfile::Atmega328P:
        return 0;
    }
    return 0;
}

void Machine::peripheralWrite32(uint32_t addr, uint32_t value, uint64_t cycles)
{
    if (!m_board)
        return;
    if (addr >= kSysTickBase && addr < kSysTickBase + 0x10) {
        systickWrite(addr - kSysTickBase, value, cycles);
        return;
    }

    switch (m_board->profile) {
    case McuProfile::Stm32F103:
        if (addr >= kStmGpioA && addr < kStmGpioA + 0x400) {
            gpioWriteRegister(kStmGpioA, addr - kStmGpioA, value, cycles);
            return;
        }
        if (addr >= kStmGpioB && addr < kStmGpioB + 0x400) {
            gpioWriteRegister(kStmGpioB, addr - kStmGpioB, value, cycles);
            return;
        }
        if (addr >= kStmGpioC && addr < kStmGpioC + 0x400) {
            gpioWriteRegister(kStmGpioC, addr - kStmGpioC, value, cycles);
            return;
        }
        if (addr >= kUsart1Base && addr < kUsart1Base + 0x400) {
            const uint32_t off = addr - kUsart1Base;
            if (off == 0x04)
                uartTx(uint8_t(value & 0xFFu));
            else if (off == 0x0C)
                m_uartCtrl = value;
            return;
        }
        if (addr >= kAdc1Base && addr < kAdc1Base + 0x400) {
            const uint32_t off = addr - kAdc1Base;
            if (off == 0x00) {
                m_stmAdcSr &= ~(value & 0x2u);
            } else if (off == 0x08) {
                m_stmAdcCr2 = value;
                if ((value & 1u) && (value & (1u << 22))) {
                    const uint32_t ch = m_stmAdcSqr3 & 0x1Fu;
                    const double v = adcVoltage(ch, cycles);
                    m_stmAdcDr = clamp_u32(v / 3.3 * 4095.0, 0, 4095);
                    m_stmAdcSr |= 0x2u;
                    m_stmAdcCr2 &= ~(1u << 22);
                }
            } else if (off == 0x34) {
                m_stmAdcSqr3 = value;
            }
            return;
        }
        return;

    case McuProfile::Gd32vf103:
        if (addr >= kStmGpioA && addr < kStmGpioA + 0x400) {
            gpioWriteRegister(kStmGpioA, addr - kStmGpioA, value, cycles);
            return;
        }
        if (addr >= kStmGpioB && addr < kStmGpioB + 0x400) {
            gpioWriteRegister(kStmGpioB, addr - kStmGpioB, value, cycles);
            return;
        }
        if (addr >= kStmGpioC && addr < kStmGpioC + 0x400) {
            gpioWriteRegister(kStmGpioC, addr - kStmGpioC, value, cycles);
            return;
        }
        if (addr >= kUsart1Base && addr < kUsart1Base + 0x400) {
            const uint32_t off = addr - kUsart1Base;
            if (off == 0x04)
                uartTx(uint8_t(value & 0xFFu));
            else if (off == 0x0C)
                m_uartCtrl = value;
            return;
        }
        return;

    case McuProfile::Rp2040:
        if (addr >= kRpSioBase && addr < kRpSioBase + 0x100) {
            sioWriteRegister(addr - kRpSioBase, value, cycles);
            return;
        }
        if (addr >= kRpIoBank0 && addr < kRpIoBank0 + 0x400) {
            const uint32_t off = addr - kRpIoBank0;
            for (uint32_t x = 0; x < 30; ++x) {
                if (off == 0x04u + 8u * x) {
                    m_rpFuncsel[x] = value & 0x1Fu;
                    m_netsDirty = true;
                    solveNets(cycles, true);
                    return;
                }
            }
            return;
        }
        if (addr >= kRpPadsBank0 && addr < kRpPadsBank0 + 0x200) {
            const uint32_t off = addr - kRpPadsBank0;
            if (off >= 0x04) {
                const uint32_t x = (off - 0x04) / 4;
                if (x < 30 && (off - 0x04) % 4 == 0) {
                    m_rpPads[x] = value;
                    m_netsDirty = true;
                    solveNets(cycles, true);
                }
            }
            return;
        }
        if (addr >= kRpUart0 && addr < kRpUart0 + 0x400) {
            switch (addr - kRpUart0) {
            case 0x00:
                uartTx(uint8_t(value & 0xFFu));
                break;
            case 0x30:
                m_uartCtrl = value;
                break;
            default:
                break;
            }
            return;
        }
        if (addr >= kRpAdcBase && addr < kRpAdcBase + 0x100) {
            const uint32_t off = addr - kRpAdcBase;
            if (off == 0x00) {
                m_rpAdcCs = value;
                if ((value & 1u) && (value & (1u << 3))) {
                    const uint32_t ch = (value >> 12) & 0x7u;
                    const double v = adcVoltage(ch, cycles);
                    m_rpAdcResult = clamp_u32(v / 3.3 * 4095.0, 0, 4095);
                    m_rpAdcCs = (value & ~(1u << 3)) | (1u << 8) | 1u;
                }
            } else if (off == 0x04) {
                m_rpAdcResult = value & 0xFFFu;
            }
            return;
        }
        return;

    case McuProfile::Atmega328P:
        return;
    }
}

uint8_t Machine::avrReadIo(uint32_t addr, uint64_t cycles)
{
    auto portBits = [&](int port) {
        if (m_netsDirty)
            solveNets(cycles, false);
        uint8_t bits = 0;
        for (const auto& rt : m_boardPins) {
            if (rt.def && rt.def->port == port && rt.def->bit >= 0 && rt.def->bit < 8 && rt.level)
                bits |= uint8_t(1u << rt.def->bit);
        }
        return bits;
    };
    switch (addr) {
    case 0x23:
        return portBits(1);
    case 0x24:
        return m_avrPorts[1].ddr;
    case 0x25:
        return m_avrPorts[1].port;
    case 0x26:
        return portBits(2);
    case 0x27:
        return m_avrPorts[2].ddr;
    case 0x28:
        return m_avrPorts[2].port;
    case 0x29:
        return portBits(3);
    case 0x2A:
        return m_avrPorts[3].ddr;
    case 0x2B:
        return m_avrPorts[3].port;
    case 0x78:
        m_avrAdcCsra &= ~0x10u;
        return uint8_t(m_avrAdcData & 0xFFu);
    case 0x79:
        return uint8_t((m_avrAdcData >> 8) & 0x03u);
    case 0x7A:
        return uint8_t(m_avrAdcCsra & 0xFFu);
    case 0x7C:
        return uint8_t(m_avrAdcMux & 0xFFu);
    case 0xC0:
        return uint8_t(0x60u | (uartRxReady() ? 0x80u : 0x00u)); // UDRE | TXC | RXC
    case 0xC1:
        return 0x18u;
    case 0xC2:
        return 0x06u;
    case 0xC6:
        return uartRxReady() ? uartRx() : 0u;
    default:
        return 0;
    }
}

void Machine::avrWriteIo(uint32_t addr, uint8_t value, uint64_t cycles)
{
    switch (addr) {
    case 0x23: // PINB: writing ones toggles PORTB
        m_avrPorts[1].port ^= value;
        m_netsDirty = true;
        solveNets(cycles, true);
        break;
    case 0x24:
        avrWritePort(1, 0, value, cycles);
        break;
    case 0x25:
        avrWritePort(1, 1, value, cycles);
        break;
    case 0x26:
        m_avrPorts[2].port ^= value;
        m_netsDirty = true;
        solveNets(cycles, true);
        break;
    case 0x27:
        avrWritePort(2, 0, value, cycles);
        break;
    case 0x28:
        avrWritePort(2, 1, value, cycles);
        break;
    case 0x29:
        m_avrPorts[3].port ^= value;
        m_netsDirty = true;
        solveNets(cycles, true);
        break;
    case 0x2A:
        avrWritePort(3, 0, value, cycles);
        break;
    case 0x2B:
        avrWritePort(3, 1, value, cycles);
        break;
    case 0x7A: {
        if (value & 0x10u) {
            m_avrAdcCsra &= ~0x10u;
        }
        m_avrAdcCsra = value;
        if ((value & 0x80u) && (value & 0x40u)) {
            const uint32_t ch = m_avrAdcMux & 0x07u;
            const double v = adcVoltage(ch, cycles);
            m_avrAdcData = clamp_u32(v / 3.3 * 1023.0, 0, 1023);
            m_avrAdcCsra = (value & ~0x40u) | 0x10u;
        }
        break;
    }
    case 0x7C:
        m_avrAdcMux = value;
        break;
    case 0xC6:
        uartTx(value);
        break;
    default:
        break;
    }
}

// ---- Memory access -------------------------------------------------------

uint8_t Machine::read8(uint32_t addr, uint64_t cycles)
{
    if (!m_board)
        return 0;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        if (addr >= 0x20 && addr <= 0xFF)
            return avrReadIo(addr, cycles);
        if (inSram(addr, 1))
            return sramByte(addr);
        return 0;
    }
    if (inFlash(addr, 1))
        return flashByte(addr);
    if (inSram(addr, 1))
        return sramByte(addr);
    if (addr >= 0x40000000u || (addr >= 0xD0000000u && addr < 0xD0001000u))
        return uint8_t((peripheralRead32(addr & ~3u, cycles) >> ((addr & 3u) * 8u)) & 0xFFu);
    return 0;
}

uint16_t Machine::read16(uint32_t addr, uint64_t cycles)
{
    if (!m_board)
        return 0;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        if ((addr & 1u) == 0 && inSram(addr, 2)) {
            return uint16_t(sramByte(addr) | (uint16_t(sramByte(addr + 1)) << 8));
        }
        return uint16_t(read8(addr, cycles) | (uint16_t(read8(addr + 1, cycles)) << 8));
    }
    if ((addr & 1u) == 0 && inFlash(addr, 2)) {
        const uint8_t lo = flashByte(addr);
        const uint8_t hi = flashByte(addr + 1);
        return uint16_t(lo | (uint16_t(hi) << 8));
    }
    if ((addr & 1u) == 0 && inSram(addr, 2)) {
        const uint8_t lo = sramByte(addr);
        const uint8_t hi = sramByte(addr + 1);
        return uint16_t(lo | (uint16_t(hi) << 8));
    }
    return uint16_t(read8(addr, cycles) | (uint16_t(read8(addr + 1, cycles)) << 8));
}

uint32_t Machine::read32(uint32_t addr, uint64_t cycles)
{
    if (!m_board)
        return 0;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        return uint32_t(read8(addr, cycles)) | (uint32_t(read8(addr + 1, cycles)) << 8)
               | (uint32_t(read8(addr + 2, cycles)) << 16) | (uint32_t(read8(addr + 3, cycles)) << 24);
    }
    if ((addr & 3u) == 0 && inFlash(addr, 4)) {
        const uint32_t off = addr - m_board->flashBase;
        const auto* p = reinterpret_cast<const uint8_t*>(m_flash.constData() + off);
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    if ((addr & 3u) == 0 && inSram(addr, 4)) {
        const uint32_t off = addr - m_board->sramBase;
        const auto* p = reinterpret_cast<const uint8_t*>(m_sram.constData() + off);
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    if (addr >= 0x40000000u || (addr >= 0xD0000000u && addr < 0xD0001000u))
        return peripheralRead32(addr, cycles);
    if ((addr & 3u) == 0)
        return 0;
    return uint32_t(read8(addr, cycles)) | (uint32_t(read8(addr + 1, cycles)) << 8)
           | (uint32_t(read8(addr + 2, cycles)) << 16) | (uint32_t(read8(addr + 3, cycles)) << 24);
}

void Machine::write8(uint32_t addr, uint8_t value, uint64_t cycles)
{
    if (!m_board)
        return;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        if (addr >= 0x20 && addr <= 0xFF) {
            avrWriteIo(addr, value, cycles);
            return;
        }
        if (inSram(addr, 1)) {
            writeSramByte(addr, value);
            return;
        }
        return;
    }
    if (inFlash(addr, 1))
        return; // flash is read-only for the CPU
    if (inSram(addr, 1)) {
        writeSramByte(addr, value);
        return;
    }
    if (addr >= 0x40000000u || (addr >= 0xD0000000u && addr < 0xD0001000u)) {
        const uint32_t aligned = addr & ~3u;
        const uint32_t old = peripheralRead32(aligned, cycles);
        const uint32_t shift = (addr & 3u) * 8u;
        const uint32_t updated = (old & ~(0xFFu << shift)) | (uint32_t(value) << shift);
        peripheralWrite32(aligned, updated, cycles);
    }
}

void Machine::write16(uint32_t addr, uint16_t value, uint64_t cycles)
{
    if (!m_board)
        return;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        if ((addr & 1u) == 0 && inSram(addr, 2)) {
            writeSramByte(addr, uint8_t(value & 0xFFu));
            writeSramByte(addr + 1, uint8_t(value >> 8));
            return;
        }
        write8(addr, uint8_t(value & 0xFFu), cycles);
        write8(addr + 1, uint8_t(value >> 8), cycles);
        return;
    }
    if (inFlash(addr, 2))
        return;
    if ((addr & 1u) == 0 && inSram(addr, 2)) {
        writeSramByte(addr, uint8_t(value & 0xFFu));
        writeSramByte(addr + 1, uint8_t(value >> 8));
        return;
    }
    if (addr >= 0x40000000u || (addr >= 0xD0000000u && addr < 0xD0001000u)) {
        const uint32_t aligned = addr & ~3u;
        const uint32_t old = peripheralRead32(aligned, cycles);
        const uint32_t shift = (addr & 3u) * 8u;
        const uint32_t updated = (old & ~(0xFFFFu << shift)) | (uint32_t(value) << shift);
        peripheralWrite32(aligned, updated, cycles);
        return;
    }
    write8(addr, uint8_t(value & 0xFFu), cycles);
    write8(addr + 1, uint8_t(value >> 8), cycles);
}

void Machine::write32(uint32_t addr, uint32_t value, uint64_t cycles)
{
    if (!m_board)
        return;
    m_lastAccessCycles = cycles;
    if (m_board->profile == McuProfile::Atmega328P) {
        write8(addr, uint8_t(value & 0xFFu), cycles);
        write8(addr + 1, uint8_t((value >> 8) & 0xFFu), cycles);
        write8(addr + 2, uint8_t((value >> 16) & 0xFFu), cycles);
        write8(addr + 3, uint8_t((value >> 24) & 0xFFu), cycles);
        return;
    }
    if (inFlash(addr, 4))
        return;
    if ((addr & 3u) == 0 && inSram(addr, 4)) {
        const uint32_t off = addr - m_board->sramBase;
        auto* p = reinterpret_cast<uint8_t*>(m_sram.data() + off);
        p[0] = uint8_t(value & 0xFFu);
        p[1] = uint8_t((value >> 8) & 0xFFu);
        p[2] = uint8_t((value >> 16) & 0xFFu);
        p[3] = uint8_t((value >> 24) & 0xFFu);
        return;
    }
    if (addr >= 0x40000000u || (addr >= 0xD0000000u && addr < 0xD0001000u)) {
        peripheralWrite32(addr, value, cycles);
        return;
    }
    write8(addr, uint8_t(value & 0xFFu), cycles);
    write8(addr + 1, uint8_t((value >> 8) & 0xFFu), cycles);
    write8(addr + 2, uint8_t((value >> 16) & 0xFFu), cycles);
    write8(addr + 3, uint8_t((value >> 24) & 0xFFu), cycles);
}

// ---- Electrical solver ---------------------------------------------------

double Machine::adcVoltage(uint32_t channel, uint64_t cycles)
{
    if (!m_board)
        return 0.0;
    if (m_netsDirty)
        solveNets(cycles, false);
    for (const auto& rt : m_boardPins) {
        if (!rt.def || rt.def->adcChannel != int(channel))
            continue;
        const int g = rt.group;
        if (g < 0 || g >= m_groupCount)
            return 0.0;
        if (m_groupHasAnalog.value(g, 0))
            return m_groupAnalog.value(g, 0.0);
        return rt.voltage;
    }
    return 0.0;
}

void Machine::solveNets(uint64_t cycles, bool trackEdges)
{
    if (!m_board || m_groupCount <= 0) {
        m_netsDirty = false;
        return;
    }
    m_netsDirty = false;

    QVector<uint8_t> high(m_groupCount, 0);
    QVector<uint8_t> low(m_groupCount, 0);
    QVector<double> analog(m_groupCount, 0.0);
    QVector<uint8_t> hasAnalog(m_groupCount, 0);

    auto seedHigh = [&](int g, uint8_t s) {
        if (g >= 0 && g < m_groupCount && s > high[g])
            high[g] = s;
    };
    auto seedLow = [&](int g, uint8_t s) {
        if (g >= 0 && g < m_groupCount && s > low[g])
            low[g] = s;
    };

    // Power rails and MCU pin drivers.
    for (const auto& rt : m_boardPins) {
        if (!rt.def || rt.group < 0)
            continue;
        if (rt.def->kind == QLatin1String("power")) {
            if (rt.def->powerRole == QLatin1String("gnd"))
                seedLow(rt.group, 3);
            else if (rt.def->powerRole == QLatin1String("3v3") || rt.def->powerRole == QLatin1String("5v"))
                seedHigh(rt.group, 3);
            continue;
        }
        if (rt.def->kind == QLatin1String("special"))
            continue;
        bool dh = false, dl = false, ph = false, pl = false;
        bool ok = false;
        if (m_board->profile == McuProfile::Atmega328P) {
            ok = avrOutput(uint32_t(rt.def->port), uint32_t(rt.def->bit), dh, dl, ph, pl);
        } else if (m_board->profile == McuProfile::Rp2040) {
            ok = sioOutput(uint32_t(rt.def->gpio), dh, dl, ph, pl);
        } else {
            ok = gpioOutput(uint32_t(rt.def->port), uint32_t(rt.def->bit), dh, dl, ph, pl);
        }
        if (!ok)
            continue;
        if (dh)
            seedHigh(rt.group, 3);
        if (dl)
            seedLow(rt.group, 3);
        if (ph)
            seedHigh(rt.group, 1);
        if (pl)
            seedLow(rt.group, 1);
    }

    // Analog sources (potentiometers and sensor modules).
    for (const Device& d : m_devices) {
        double normalized = 0.0;
        double voltage = 0.0;
        bool isAnalog = false;
        switch (d.kind) {
        case PartKind::Potentiometer:
            normalized = qBound(0.0, d.props.value(QStringLiteral("value"), 0.5).toDouble(), 1.0);
            voltage = normalized * 3.3;
            isAnalog = true;
            break;
        case PartKind::Photoresistor:
            normalized = qBound(0.0, d.props.value(QStringLiteral("light"), 0.5).toDouble(), 1.0);
            voltage = 0.15 + normalized * 3.0;
            isAnalog = true;
            break;
        case PartKind::TemperatureSensor: {
            const double temp = qBound(10.0, d.props.value(QStringLiteral("temperature"), 25.0).toDouble(), 45.0);
            normalized = (temp - 10.0) / 35.0;
            voltage = 0.5 + normalized * 2.3;
            isAnalog = true;
            break;
        }
        default:
            break;
        }
        if (!isAnalog)
            continue;
        const int g = groupAt(d.pinNodes.value(QStringLiteral("SIG"), -1));
        if (g >= 0) {
            analog[g] = voltage;
            hasAnalog[g] = 1;
        }
    }

    // Build conductive edges: resistors (medium) and pressed buttons (strong).
    struct Edge {
        int u;
        int v;
        uint8_t strength;
    };
    QVector<Edge> edges;
    edges.reserve(m_resistorEdges.size() + m_pressedButtons.size());
    for (const auto& e : m_resistorEdges)
        edges.append({e.first, e.second, 2});
    for (const Device& d : m_devices) {
        if (d.kind != PartKind::Button || !m_pressedButtons.contains(d.compId))
            continue;
        const int ga = groupAt(d.pinNodes.value(QStringLiteral("A"), -1));
        const int gb = groupAt(d.pinNodes.value(QStringLiteral("B"), -1));
        if (ga >= 0 && gb >= 0)
            edges.append({ga, gb, 3});
    }

    // Max-min propagation of high and low potentials through conductive edges.
    bool changed = true;
    int guard = m_groupCount + 4;
    while (changed && guard-- > 0) {
        changed = false;
        for (const Edge& e : edges) {
            if (high[e.u] > 0) {
                const uint8_t cand = uint8_t(std::min<int>(high[e.u], e.strength));
                if (cand > high[e.v]) {
                    high[e.v] = cand;
                    changed = true;
                }
            }
            if (high[e.v] > 0) {
                const uint8_t cand = uint8_t(std::min<int>(high[e.v], e.strength));
                if (cand > high[e.u]) {
                    high[e.u] = cand;
                    changed = true;
                }
            }
            if (low[e.u] > 0) {
                const uint8_t cand = uint8_t(std::min<int>(low[e.u], e.strength));
                if (cand > low[e.v]) {
                    low[e.v] = cand;
                    changed = true;
                }
            }
            if (low[e.v] > 0) {
                const uint8_t cand = uint8_t(std::min<int>(low[e.v], e.strength));
                if (cand > low[e.u]) {
                    low[e.u] = cand;
                    changed = true;
                }
            }
        }
    }

    m_high = high;
    m_low = low;
    m_groupAnalog = analog;
    m_groupHasAnalog = hasAnalog;

    m_shortCircuit = false;
    QVector<uint8_t> level(m_groupCount, 0);
    QVector<double> voltage(m_groupCount, 0.0);
    for (int g = 0; g < m_groupCount; ++g) {
        const uint8_t h = high[g];
        const uint8_t l = low[g];
        const bool strong = (h >= 2 || l >= 2);
        if (h >= 3 && l >= 3)
            m_shortCircuit = true;
        int lv = 0;
        double v = 0.0;
        if (strong) {
            lv = h > l ? 1 : 0;
            v = lv ? 3.3 : 0.0;
        } else if (hasAnalog[g]) {
            v = analog[g];
            lv = v >= 1.65 ? 1 : 0;
        } else {
            lv = h > l ? 1 : 0;
            v = lv ? 3.3 : 0.0;
        }
        level[g] = uint8_t(lv);
        voltage[g] = v;
    }

    bool onboard = false;
    const int onboardIndex = m_board->onboardLedPin.isEmpty() ? -1 : boardPinIndex(m_board->onboardLedPin);
    for (int i = 0; i < m_boardPins.size(); ++i) {
        BoardPinRuntime& rt = m_boardPins[i];
        const int g = rt.group;
        if (g < 0 || g >= m_groupCount)
            continue;
        const int newLevel = level[g];
        if (trackEdges && newLevel != rt.level) {
            EdgeSample& es = m_edgeSamples[i];
            if (newLevel == 1) {
                es.hasRise = true;
                es.riseCycle = cycles;
            } else if (es.hasRise) {
                const double us = double(cycles - es.riseCycle) * 1000000.0 / double(m_board->clockHz);
                es.lastPulseUs = us;
                es.hasRise = false;
            }
        }
        rt.level = newLevel;
        rt.voltage = voltage[g];
        rt.analog = hasAnalog[g] != 0;
        if (i == onboardIndex)
            onboard = m_board->onboardLedActiveLow ? (newLevel == 0) : (newLevel == 1);
    }
    m_onboardLedOn = onboard;
    updateDeviceStates();
}

void Machine::updateDeviceStates()
{
    auto groupHigh = [&](const Device& d, const QString& pin) -> uint8_t {
        const int g = groupAt(d.pinNodes.value(pin, -1));
        return (g >= 0 && g < m_high.size()) ? m_high.at(g) : 0;
    };
    auto groupLow = [&](const Device& d, const QString& pin) -> uint8_t {
        const int g = groupAt(d.pinNodes.value(pin, -1));
        return (g >= 0 && g < m_low.size()) ? m_low.at(g) : 0;
    };

    QVariantMap states;
    for (Device& d : m_devices) {
        QVariantMap st;
        st.insert(QStringLiteral("kind"), d.partId);
        switch (d.kind) {
        case PartKind::Led: {
            const bool on = groupHigh(d, QStringLiteral("A")) >= 2 && groupLow(d, QStringLiteral("K")) >= 2;
            d.on = on;
            st.insert(QStringLiteral("on"), on);
            st.insert(QStringLiteral("brightness"), on ? 1.0 : 0.0);
            st.insert(QStringLiteral("color"), d.props.value(QStringLiteral("color"), QStringLiteral("red")));
            break;
        }
        case PartKind::RgbLed: {
            d.r = groupHigh(d, QStringLiteral("R")) >= 2 && groupLow(d, QStringLiteral("K")) >= 2;
            d.g = groupHigh(d, QStringLiteral("G")) >= 2 && groupLow(d, QStringLiteral("K")) >= 2;
            d.b = groupHigh(d, QStringLiteral("B")) >= 2 && groupLow(d, QStringLiteral("K")) >= 2;
            d.on = d.r || d.g || d.b;
            st.insert(QStringLiteral("on"), d.on);
            st.insert(QStringLiteral("r"), d.r);
            st.insert(QStringLiteral("g"), d.g);
            st.insert(QStringLiteral("b"), d.b);
            break;
        }
        case PartKind::Resistor:
            st.insert(QStringLiteral("resistance"), d.props.value(QStringLiteral("resistance"), QStringLiteral("330")));
            break;
        case PartKind::Button:
            d.pressed = m_pressedButtons.contains(d.compId);
            st.insert(QStringLiteral("pressed"), d.pressed);
            break;
        case PartKind::Buzzer: {
            d.on = groupHigh(d, QStringLiteral("+")) >= 2 && groupLow(d, QStringLiteral("-")) >= 2;
            st.insert(QStringLiteral("on"), d.on);
            break;
        }
        case PartKind::Potentiometer: {
            d.value = qBound(0.0, d.props.value(QStringLiteral("value"), 0.5).toDouble(), 1.0);
            d.voltage = d.value * 3.3;
            st.insert(QStringLiteral("value"), d.value);
            st.insert(QStringLiteral("voltage"), d.voltage);
            break;
        }
        case PartKind::Photoresistor: {
            d.value = qBound(0.0, d.props.value(QStringLiteral("light"), 0.5).toDouble(), 1.0);
            d.voltage = 0.15 + d.value * 3.0;
            st.insert(QStringLiteral("value"), d.value);
            st.insert(QStringLiteral("voltage"), d.voltage);
            break;
        }
        case PartKind::TemperatureSensor: {
            const double temp = qBound(10.0, d.props.value(QStringLiteral("temperature"), 25.0).toDouble(), 45.0);
            d.value = (temp - 10.0) / 35.0;
            d.voltage = 0.5 + d.value * 2.3;
            st.insert(QStringLiteral("temperature"), temp);
            st.insert(QStringLiteral("value"), d.value);
            st.insert(QStringLiteral("voltage"), d.voltage);
            break;
        }
        case PartKind::SevenSegment: {
            int bits = 0;
            const QStringList segs = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                                      QStringLiteral("d"), QStringLiteral("e"), QStringLiteral("f"),
                                      QStringLiteral("g"), QStringLiteral("dp")};
            const bool commonLow = groupLow(d, QStringLiteral("com")) >= 2;
            for (int i = 0; i < segs.size(); ++i) {
                if (commonLow && groupHigh(d, segs.at(i)) >= 2)
                    bits |= (1 << i);
            }
            d.segments = bits;
            d.on = bits != 0;
            st.insert(QStringLiteral("on"), d.on);
            st.insert(QStringLiteral("segments"), bits);
            st.insert(QStringLiteral("color"), d.props.value(QStringLiteral("color"), QStringLiteral("red")));
            break;
        }
        case PartKind::DcMotor: {
            const bool fwd = groupHigh(d, QStringLiteral("+")) >= 2 && groupLow(d, QStringLiteral("-")) >= 2;
            const bool rev = groupLow(d, QStringLiteral("+")) >= 2 && groupHigh(d, QStringLiteral("-")) >= 2;
            d.on = fwd || rev;
            d.speed = d.on ? (rev ? -1.0 : 1.0) : 0.0;
            st.insert(QStringLiteral("on"), d.on);
            st.insert(QStringLiteral("speed"), d.speed);
            break;
        }
        case PartKind::Servo: {
            const int g = groupAt(d.pinNodes.value(QStringLiteral("SIG"), -1));
            bool updated = false;
            for (int i = 0; i < m_boardPins.size(); ++i) {
                const auto& rt = m_boardPins.at(i);
                if (!rt.def || rt.def->kind == QLatin1String("power") || rt.def->kind == QLatin1String("special"))
                    continue;
                if (rt.group == g && i < m_edgeSamples.size()) {
                    const double pulse = m_edgeSamples.at(i).lastPulseUs;
                    if (pulse >= 500.0 && pulse <= 2500.0) {
                        d.angle = qBound(0.0, (pulse - 1000.0) / 1000.0 * 180.0, 180.0);
                        updated = true;
                    }
                    break;
                }
            }
            Q_UNUSED(updated);
            st.insert(QStringLiteral("angle"), d.angle);
            st.insert(QStringLiteral("on"), d.angle > 0.5 && d.angle < 179.5);
            break;
        }
        }
        states.insert(d.compId, st);
    }
    m_deviceStates = states;
}

// ---- Traces --------------------------------------------------------------

void Machine::sampleTraces()
{
    if (m_traceSpecs.isEmpty())
        return;
    for (int i = 0; i < m_traceSpecs.size(); ++i) {
        const TraceSpec& spec = m_traceSpecs.at(i);
        float value = 0.0f;
        if (spec.pinIndex >= 0 && spec.pinIndex < m_boardPins.size()) {
            const auto& rt = m_boardPins.at(spec.pinIndex);
            value = spec.kind == QLatin1String("analog") ? float(rt.voltage) : float(rt.level);
        }
        QVector<float>& samples = m_traceSamples[i];
        if (samples.size() >= kTraceLength)
            samples.removeFirst();
        while (samples.size() < kTraceLength - 1)
            samples.append(0.0f);
        samples.append(value);
    }
}

QVariantList Machine::traces() const
{
    QVariantList list;
    for (int i = 0; i < m_traceSpecs.size(); ++i) {
        const TraceSpec& spec = m_traceSpecs.at(i);
        QVariantMap map;
        QString pin;
        if (spec.pinIndex >= 0 && spec.pinIndex < m_boardPins.size() && m_boardPins.at(spec.pinIndex).def)
            pin = m_boardPins.at(spec.pinIndex).def->label;
        map.insert(QStringLiteral("pin"), pin);
        map.insert(QStringLiteral("componentId"), spec.componentId);
        map.insert(QStringLiteral("partId"), spec.partId);
        map.insert(QStringLiteral("kind"), spec.kind);
        QVariantList values;
        values.reserve(kTraceLength);
        for (float v : m_traceSamples.value(i))
            values.append(double(v));
        map.insert(QStringLiteral("values"), values);
        list.append(map);
    }
    return list;
}

QVariantList Machine::pinStates() const
{
    QVariantList list;
    for (const auto& rt : m_boardPins) {
        if (!rt.def)
            continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), rt.def->id);
        m.insert(QStringLiteral("label"), rt.def->label);
        m.insert(QStringLiteral("kind"), rt.def->kind);
        m.insert(QStringLiteral("adcChannel"), rt.def->adcChannel);
        m.insert(QStringLiteral("level"), rt.level);
        m.insert(QStringLiteral("voltage"), rt.voltage);
        m.insert(QStringLiteral("analog"), rt.analog);
        list.append(m);
    }
    return list;
}

void Machine::runCycles(uint64_t cycles)
{
    if (!m_hasFirmware || !m_core || m_core->faulted())
        return;
    const uint64_t executed = m_core->run(cycles);
    m_cycles = m_core->cycles();
    m_lastAccessCycles = m_cycles;
    if (executed > 0) {
        solveNets(m_cycles, true);
    } else if (m_core->halted()) {
        // Sleeping core: keep timelines advancing while idling.
        m_cycles += cycles;
        solveNets(m_cycles, true);
    }
}

} // namespace swmcu::sim
