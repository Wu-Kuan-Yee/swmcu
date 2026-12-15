// SPDX-License-Identifier: MIT
#pragma once

#include "bus.h"
#include "firmware.h"

#include "model/catalog.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <memory>

namespace swmcu::sim {

class CpuCore;

// Complete simulated MCU board + attached circuit.
//
// Machine is a self-contained, single-threaded simulation object. It owns the
// CPU core, flash/SRAM, MCU peripherals, the circuit netlist and all attached
// devices. The UI layer talks to it only through SimulationController and its
// worker thread.
//
// It also implements Bus directly so CPU cores can perform memory-mapped I/O.
class Machine final : public Bus {
public:
    Machine();
    ~Machine() override;

    // Full configuration of board, circuit and optional firmware. Resets CPU.
    bool configure(const QJsonObject& project, const FirmwareImage* firmware, QString* error = nullptr);

    // Update components/wires/properties in place. Returns false when the board
    // changed; the caller must then call configure().
    bool applyCircuit(const QJsonObject& project);

    // Load firmware into flash and reset the machine.
    bool loadFirmware(const FirmwareImage& image, QString* error = nullptr);

    // Reset CPU, SRAM, peripherals and devices, keeping flash/firmware.
    void reset();

    // Run the CPU for at most `cycles` cycles and update the electrical model.
    void runCycles(uint64_t cycles);

    void setButtonPressed(const QString& componentId, bool pressed);
    void feedSerial(const QByteArray& bytes);

    // Append one sample to every trace ring buffer.
    void sampleTraces();

    // ---- Bus interface ---------------------------------------------------
    uint32_t bootAddress() const override;
    uint8_t read8(uint32_t addr, uint64_t cycles) override;
    uint16_t read16(uint32_t addr, uint64_t cycles) override;
    uint32_t read32(uint32_t addr, uint64_t cycles) override;
    void write8(uint32_t addr, uint8_t value, uint64_t cycles) override;
    void write16(uint32_t addr, uint16_t value, uint64_t cycles) override;
    void write32(uint32_t addr, uint32_t value, uint64_t cycles) override;
    uint16_t readProgram16(uint32_t byteAddress) override;
    uint8_t readProgram8(uint32_t byteAddress) override;
    bool isExecutable(uint32_t byteAddress) const override;

    // ---- Snapshot / inspection -------------------------------------------
    bool hasFirmware() const { return m_hasFirmware; }
    bool isFaulted() const;
    QString faultMessage() const;
    bool shortCircuit() const { return m_shortCircuit; }
    bool onboardLedOn() const { return m_onboardLedOn; }
    QString boardId() const { return m_boardId; }
    const model::BoardDef* board() const { return m_board; }
    quint32 clockHz() const { return m_board ? m_board->clockHz : 0; }
    uint64_t cycles() const { return m_cycles; }
    uint64_t simTimeUs() const;
    uint32_t pc() const;
    QVariantMap cpuState() const;
    QVariantMap deviceStates() const { return m_deviceStates; }
    QVariantList pinStates() const;
    QVariantList traces() const;
    QByteArray takeSerial();
    uint32_t flashUsed() const { return m_flashUsed; }
    QString firmwareName() const { return m_firmwareName; }
    uint32_t firmwareSize() const { return m_firmwareSize; }
    uint32_t resetEpoch() const { return m_resetEpoch; }

    // Exposed for tests.
    bool hasButton(const QString& componentId) const;

private:
    struct Component {
        QString id;
        QString partId;
        bool isBoard = false;
        double x = 0.0;
        double z = 0.0;
        double rotation = 0.0;
        QVariantMap props;
        const model::PartDef* part = nullptr;
    };

    struct Wire {
        QString id;
        QString fromComp;
        QString fromPin;
        QString toComp;
        QString toPin;
        QString color;
        bool soldered = false;
    };

    struct Device {
        QString compId;
        QString partId;
        const model::PartDef* part = nullptr;
        model::PartKind kind = model::PartKind::Resistor;
        QVariantMap props;
        QHash<QString, int> pinNodes;
        // Cached state.
        bool on = false;
        bool pressed = false;
        bool r = false;
        bool g = false;
        bool b = false;
        int segments = 0;
        double value = 0.0;
        double voltage = 0.0;
        double angle = 90.0;
        double speed = 0.0;
    };

    struct BoardPinRuntime {
        const model::PinDef* def = nullptr;
        int node = -1;
        int group = -1;
        int level = 0;
        double voltage = 0.0;
        bool analog = false;
    };

    struct TraceSpec {
        int pinIndex = -1;
        QString componentId;
        QString partId;
        QString kind; // digital, analog
    };

    struct EdgeSample {
        bool hasRise = false;
        uint64_t riseCycle = 0;
        double lastPulseUs = 0.0;
    };

    void rebuildCircuit(const QJsonObject& project, bool keepPeripherals);
    void rebuildNets();
    void resetPeripherals();
    void resetMemory();
    bool decodeCircuit(const QJsonObject& project, QString* error);

    // Memory helpers.
    bool inFlash(uint32_t addr, uint32_t len = 1) const;
    bool inSram(uint32_t addr, uint32_t len = 1) const;
    uint8_t flashByte(uint32_t addr) const;
    uint8_t sramByte(uint32_t addr) const;
    void writeSramByte(uint32_t addr, uint8_t value);
    uint32_t readMem32(uint32_t addr, uint64_t cycles);
    uint16_t readMem16(uint32_t addr, uint64_t cycles);
    void writeMem16(uint32_t addr, uint16_t value, uint64_t cycles);
    void writeMem32(uint32_t addr, uint32_t value, uint64_t cycles);

    // Peripheral dispatch for ARM/RISC-V style 32-bit memory-mapped I/O.
    uint32_t peripheralRead32(uint32_t addr, uint64_t cycles);
    void peripheralWrite32(uint32_t addr, uint32_t value, uint64_t cycles);
    uint8_t avrReadIo(uint32_t addr, uint64_t cycles);
    void avrWriteIo(uint32_t addr, uint8_t value, uint64_t cycles);

    // GPIO helpers.
    bool gpioOutput(uint32_t port, uint32_t bit, bool& driveHigh, bool& driveLow, bool& pullHigh,
                    bool& pullLow) const;
    bool sioOutput(uint32_t gpio, bool& driveHigh, bool& driveLow, bool& pullHigh, bool& pullLow) const;
    bool avrOutput(uint32_t port, uint32_t bit, bool& driveHigh, bool& driveLow, bool& pullHigh,
                   bool& pullLow) const;
    void gpioWriteRegister(uint32_t base, uint32_t offset, uint32_t value, uint64_t cycles);
    void sioWriteRegister(uint32_t offset, uint32_t value, uint64_t cycles);
    void avrWritePort(uint32_t port, uint32_t offset, uint8_t value, uint64_t cycles);
    uint32_t gpioReadRegister(uint32_t base, uint32_t offset, uint64_t cycles) const;

    // Electrical solver.
    void solveNets(uint64_t cycles, bool trackEdges = true);
    void updateDeviceStates();
    double adcVoltage(uint32_t channel, uint64_t cycles);
    void rebuildTraces();
    int groupAt(int node) const { return (node >= 0 && node < m_nodeGroup.size()) ? m_nodeGroup.at(node) : -1; }
    int boardPinIndex(const QString& pinId) const;

    // SysTick.
    uint32_t systickRead(uint32_t offset, uint64_t cycles);
    void systickWrite(uint32_t offset, uint32_t value, uint64_t cycles);
    void systickReset();

    // USART.
    void uartTx(uint8_t byte);
    uint8_t uartRx();
    bool uartRxReady() const { return !m_rxQueue.isEmpty(); }

    const model::BoardDef* m_board = nullptr;
    QString m_boardId;
    QString m_boardCompId = QStringLiteral("mcu");
    std::unique_ptr<CpuCore> m_core;
    QByteArray m_flash;
    QByteArray m_sram;
    bool m_hasFirmware = false;
    QString m_firmwareName;
    uint32_t m_firmwareSize = 0;
    uint32_t m_flashUsed = 0;
    uint64_t m_cycles = 0;
    uint64_t m_lastAccessCycles = 0;
    uint32_t m_resetEpoch = 0;

    QVector<Component> m_components;
    QVector<Wire> m_wires;
    QVector<Device> m_devices;
    QVector<BoardPinRuntime> m_boardPins;
    QHash<QString, int> m_pinNode; // "component\x1fpin" -> node
    QHash<QString, int> m_boardPinIndex; // pin id -> index into m_boardPins
    QVector<int> m_nodeGroup;
    int m_groupCount = 0;
    QVector<QPair<int, int>> m_resistorEdges; // groups
    QVector<QPair<int, int>> m_buttonEdges;   // groups (pressed buttons only)
    QVector<int> m_analogGroups;              // per device? filled dynamically
    QSet<QString> m_pressedButtons;

    // Last solved electrical state per group.
    QVector<uint8_t> m_high;
    QVector<uint8_t> m_low;
    QVector<double> m_groupAnalog;
    QVector<uint8_t> m_groupHasAnalog;
    bool m_shortCircuit = false;
    bool m_netsDirty = true;

    // Device states.
    QVariantMap m_deviceStates;
    QVector<EdgeSample> m_edgeSamples;
    bool m_onboardLedOn = false;

    // Trace buffers.
    QVector<TraceSpec> m_traceSpecs;
    QVector<QVector<float>> m_traceSamples;
    static constexpr int kTraceLength = 160;

    // Peripherals.
    struct StmGpio {
        uint32_t crl = 0x44444444u;
        uint32_t crh = 0x44444444u;
        uint32_t odr = 0u;
    };
    struct Gd32Gpio {
        uint32_t ctl0 = 0x88888888u;
        uint32_t ctl1 = 0x88888888u;
        uint32_t octl = 0u;
    };
    struct AvrPort {
        uint8_t ddr = 0;
        uint8_t port = 0;
    };
    StmGpio m_stmGpio[3];
    Gd32Gpio m_gd32Gpio[3];
    AvrPort m_avrPorts[4];
    uint32_t m_sioOut = 0;
    uint32_t m_sioOe = 0;
    uint32_t m_rpFuncsel[30] = {};
    uint32_t m_rpPads[30] = {};
    uint32_t m_uartCtrl = 0;

    // SysTick
    uint32_t m_systickCtrl = 0;
    uint32_t m_systickLoad = 0;
    uint32_t m_systickVal = 0;
    uint64_t m_systickBase = 0;
    bool m_systickCountFlag = false;
    uint64_t m_systickFlagBase = 0;
    bool m_systickFlagValid = false;

    // USART / serial
    QByteArray m_serialOut;
    QByteArray m_rxQueue;

    // ADC
    uint32_t m_stmAdcSr = 0;
    uint32_t m_stmAdcCr2 = 0;
    uint32_t m_stmAdcSqr3 = 0;
    uint32_t m_stmAdcDr = 0;
    uint32_t m_rpAdcCs = 0;
    uint32_t m_rpAdcResult = 0;
    uint32_t m_avrAdcMux = 0;
    uint32_t m_avrAdcCsra = 0;
    uint32_t m_avrAdcData = 0;
};

} // namespace swmcu::sim
