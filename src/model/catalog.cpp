// SPDX-License-Identifier: MIT
#include "catalog.h"

#include <QRegularExpression>
#include <QtMath>

#include <cmath>

namespace swmcu::model {

namespace {

PinDef pin(const QString& id, const QString& label, const QString& kind, double x, double y, double z,
           const QString& powerRole = QString())
{
    PinDef p;
    p.id = id;
    p.label = label;
    p.kind = kind;
    p.powerRole = powerRole;
    p.pos = QVector3D(float(x), float(y), float(z));
    return p;
}

PinDef boardPin(const QString& id, double x, double y, double z)
{
    if (id == QLatin1String("3V3"))
        return pin(id, id, QStringLiteral("power"), x, y, z, QStringLiteral("3v3"));
    if (id == QLatin1String("5V") || id == QLatin1String("VBUS"))
        return pin(id, id, QStringLiteral("power"), x, y, z, QStringLiteral("5v"));
    if (id.startsWith(QLatin1String("GND")))
        return pin(id, QStringLiteral("GND"), QStringLiteral("power"), x, y, z, QStringLiteral("gnd"));
    if (id == QLatin1String("AREF") || id == QLatin1String("IOREF") || id == QLatin1String("RESET")
        || id == QLatin1String("RUN")) {
        return pin(id, id, QStringLiteral("special"), x, y, z);
    }
    return pin(id, id, QStringLiteral("gpio"), x, y, z);
}

void configureBoardPins(BoardDef& board, const QStringList& rightIds, const QStringList& leftIds,
                        double inset, double zMax, double pinY)
{
    const double halfW = board.size.width() * 0.5;
    const double rightX = halfW - inset;
    const double leftX = -halfW + inset;

    auto placeRow = [&](const QStringList& ids, double x, bool isRight) {
        const int n = ids.size();
        for (int i = 0; i < n; ++i) {
            const double z = (n <= 1) ? 0.0 : (-zMax + (2.0 * zMax) * double(i) / double(n - 1));
            PinDef p = boardPin(ids.at(i), x, pinY, z);
            const QString& id = ids.at(i);

            if (board.arch == QLatin1String("arm") && board.profile == McuProfile::Stm32F103) {
                static const QRegularExpression re(QStringLiteral("^P([ABC])(\\d+)$"));
                const auto m = re.match(id);
                if (m.hasMatch()) {
                    const QString portName = m.captured(1);
                    p.port = portName == QLatin1String("A") ? 0 : (portName == QLatin1String("B") ? 1 : 2);
                    p.bit = m.captured(2).toInt();
                    if (p.port == 0 && p.bit >= 0 && p.bit <= 7)
                        p.adcChannel = p.bit;
                }
            } else if (board.arch == QLatin1String("riscv")) {
                static const QRegularExpression re(QStringLiteral("^P([ABC])(\\d+)$"));
                const auto m = re.match(id);
                if (m.hasMatch()) {
                    const QString portName = m.captured(1);
                    p.port = portName == QLatin1String("A") ? 0 : (portName == QLatin1String("B") ? 1 : 2);
                    p.bit = m.captured(2).toInt();
                }
            } else if (board.profile == McuProfile::Rp2040) {
                static const QRegularExpression re(QStringLiteral("^GP(\\d+)$"));
                const auto m = re.match(id);
                if (m.hasMatch()) {
                    p.gpio = m.captured(1).toInt();
                    p.port = 0;
                    p.bit = p.gpio;
                    if (p.gpio >= 26 && p.gpio <= 28)
                        p.adcChannel = p.gpio - 26;
                }
            } else if (board.profile == McuProfile::Atmega328P) {
                if (id.startsWith(QLatin1Char('D'))) {
                    const int d = id.mid(1).toInt();
                    if (d >= 0 && d <= 7) {
                        p.port = 3; // PORTD
                        p.bit = d;
                    } else if (d >= 8 && d <= 13) {
                        p.port = 1; // PORTB
                        p.bit = d - 8;
                    }
                    p.kind = QStringLiteral("gpio");
                } else if (id.size() == 2 && id.at(0) == QLatin1Char('A')
                           && id.at(1) >= QLatin1Char('0') && id.at(1) <= QLatin1Char('5')) {
                    const int a = id.at(1).digitValue();
                    p.port = 2; // PORTC
                    p.bit = a;
                    p.adcChannel = a;
                    p.kind = QStringLiteral("analog");
                }
            }

            board.pins.append(p);
            Q_UNUSED(isRight);
        }
    };

    placeRow(rightIds, rightX, true);
    placeRow(leftIds, leftX, false);
}

PartDef makePart(const QString& id, const QString& category, PartKind kind, const QString& glyph,
                 const QString& accent, double fw, double fd, QVector<PinDef> pins,
                 QVector<PropertyDef> props = {})
{
    PartDef p;
    p.id = id;
    p.nameKey = QStringLiteral("part.%1.name").arg(id);
    p.descKey = QStringLiteral("part.%1.desc").arg(id);
    p.category = category;
    p.kind = kind;
    p.glyph = glyph;
    p.accentRole = accent;
    p.footprint = QSizeF(fw, fd);
    p.pins = std::move(pins);
    p.properties = std::move(props);
    return p;
}

PropertyDef enumProp(const QString& key, const QString& labelKey, const QStringList& options,
                     const QVariant& defaultValue)
{
    PropertyDef p;
    p.key = key;
    p.labelKey = labelKey;
    p.type = QStringLiteral("enum");
    p.options = options;
    p.defaultValue = defaultValue;
    return p;
}

PropertyDef rangeProp(const QString& key, const QString& labelKey, double min, double max, double step,
                      double defaultValue, const QString& unit = QString())
{
    PropertyDef p;
    p.key = key;
    p.labelKey = labelKey;
    p.type = QStringLiteral("range");
    p.min = min;
    p.max = max;
    p.step = step;
    p.defaultValue = defaultValue;
    p.unit = unit;
    return p;
}

} // namespace

Catalog::Catalog()
{
    buildParts();
    buildBoards();
}

const Catalog& Catalog::instance()
{
    static const Catalog catalog;
    return catalog;
}

const BoardDef* Catalog::board(const QString& id) const
{
    for (const auto& b : m_boards) {
        if (b.id == id)
            return &b;
    }
    return nullptr;
}

const PartDef* Catalog::part(const QString& id) const
{
    for (const auto& p : m_parts) {
        if (p.id == id)
            return &p;
    }
    return nullptr;
}

QStringList Catalog::partCategories() const
{
    return {QStringLiteral("output"), QStringLiteral("input"), QStringLiteral("passive"),
            QStringLiteral("display"), QStringLiteral("motion"), QStringLiteral("sensor")};
}

void Catalog::buildParts()
{
    m_parts.clear();

    // LED ------------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("A"), QStringLiteral("A"), QStringLiteral("passive"), -0.62, 0.22, 0.0));
        pins.append(pin(QStringLiteral("K"), QStringLiteral("K"), QStringLiteral("passive"), 0.62, 0.22, 0.0));
        m_parts.append(makePart(QStringLiteral("led"), QStringLiteral("output"), PartKind::Led,
                                QStringLiteral("led"), QStringLiteral("coral"), 1.7, 1.0, pins,
                                {enumProp(QStringLiteral("color"), QStringLiteral("part.led.color"),
                                          {QStringLiteral("red"), QStringLiteral("green"), QStringLiteral("blue"),
                                           QStringLiteral("amber"), QStringLiteral("white")},
                                          QStringLiteral("red"))}));
    }

    // RGB LED --------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("R"), QStringLiteral("R"), QStringLiteral("passive"), -0.72, 0.22, 0.0));
        pins.append(pin(QStringLiteral("G"), QStringLiteral("G"), QStringLiteral("passive"), -0.24, 0.22, 0.0));
        pins.append(pin(QStringLiteral("B"), QStringLiteral("B"), QStringLiteral("passive"), 0.24, 0.22, 0.0));
        pins.append(pin(QStringLiteral("K"), QStringLiteral("K"), QStringLiteral("passive"), 0.72, 0.22, 0.0));
        m_parts.append(makePart(QStringLiteral("rgb_led"), QStringLiteral("output"), PartKind::RgbLed,
                                QStringLiteral("rgb"), QStringLiteral("violet"), 2.0, 1.1, pins));
    }

    // Buzzer ---------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("+"), QStringLiteral("+"), QStringLiteral("passive"), -0.46, 0.22, 0.0));
        pins.append(pin(QStringLiteral("-"), QStringLiteral("-"), QStringLiteral("passive"), 0.46, 0.22, 0.0));
        m_parts.append(makePart(QStringLiteral("buzzer"), QStringLiteral("output"), PartKind::Buzzer,
                                QStringLiteral("buzzer"), QStringLiteral("amber"), 1.6, 1.3, pins));
    }

    // Tactile button -------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("A"), QStringLiteral("A"), QStringLiteral("passive"), -0.58, 0.2, 0.0));
        pins.append(pin(QStringLiteral("B"), QStringLiteral("B"), QStringLiteral("passive"), 0.58, 0.2, 0.0));
        m_parts.append(makePart(QStringLiteral("button"), QStringLiteral("input"), PartKind::Button,
                                QStringLiteral("button"), QStringLiteral("accent"), 1.5, 1.3, pins));
    }

    // Potentiometer --------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("VCC"), QStringLiteral("VCC"), QStringLiteral("passive"), -0.56, 0.22, 0.74));
        pins.append(pin(QStringLiteral("SIG"), QStringLiteral("SIG"), QStringLiteral("passive"), 0.0, 0.22, 0.74));
        pins.append(pin(QStringLiteral("GND"), QStringLiteral("GND"), QStringLiteral("passive"), 0.56, 0.22, 0.74));
        m_parts.append(makePart(QStringLiteral("potentiometer"), QStringLiteral("input"), PartKind::Potentiometer,
                                QStringLiteral("pot"), QStringLiteral("cyan"), 1.9, 1.7, pins,
                                {rangeProp(QStringLiteral("value"), QStringLiteral("part.potentiometer.value"),
                                           0.0, 1.0, 0.01, 0.5)}));
    }

    // Photoresistor module -------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("VCC"), QStringLiteral("VCC"), QStringLiteral("passive"), -0.56, 0.22, 0.74));
        pins.append(pin(QStringLiteral("SIG"), QStringLiteral("SIG"), QStringLiteral("passive"), 0.0, 0.22, 0.74));
        pins.append(pin(QStringLiteral("GND"), QStringLiteral("GND"), QStringLiteral("passive"), 0.56, 0.22, 0.74));
        m_parts.append(makePart(QStringLiteral("ldr"), QStringLiteral("sensor"), PartKind::Photoresistor,
                                QStringLiteral("ldr"), QStringLiteral("emerald"), 1.9, 1.7, pins,
                                {rangeProp(QStringLiteral("light"), QStringLiteral("part.ldr.light"),
                                           0.0, 1.0, 0.01, 0.5)}));
    }

    // Temperature sensor module -------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("VCC"), QStringLiteral("VCC"), QStringLiteral("passive"), -0.56, 0.22, 0.74));
        pins.append(pin(QStringLiteral("SIG"), QStringLiteral("SIG"), QStringLiteral("passive"), 0.0, 0.22, 0.74));
        pins.append(pin(QStringLiteral("GND"), QStringLiteral("GND"), QStringLiteral("passive"), 0.56, 0.22, 0.74));
        m_parts.append(makePart(QStringLiteral("temp_sensor"), QStringLiteral("sensor"), PartKind::TemperatureSensor,
                                QStringLiteral("temp"), QStringLiteral("amber"), 1.9, 1.7, pins,
                                {rangeProp(QStringLiteral("temperature"), QStringLiteral("part.temp_sensor.temperature"),
                                           10.0, 45.0, 1.0, 25.0, QStringLiteral("°C"))}));
    }

    // Resistor -------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("A"), QStringLiteral("A"), QStringLiteral("passive"), -0.95, 0.2, 0.0));
        pins.append(pin(QStringLiteral("B"), QStringLiteral("B"), QStringLiteral("passive"), 0.95, 0.2, 0.0));
        m_parts.append(makePart(QStringLiteral("resistor"), QStringLiteral("passive"), PartKind::Resistor,
                                QStringLiteral("resistor"), QStringLiteral("muted"), 2.2, 0.8, pins,
                                {enumProp(QStringLiteral("resistance"), QStringLiteral("part.resistor.resistance"),
                                          {QStringLiteral("220"), QStringLiteral("330"), QStringLiteral("470"),
                                           QStringLiteral("1000"), QStringLiteral("4700"), QStringLiteral("10000")},
                                          QStringLiteral("330"))}));
    }

    // Seven-segment display ------------------------------------------------
    {
        QVector<PinDef> pins;
        const QStringList names = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"),
                                   QStringLiteral("e"), QStringLiteral("f"), QStringLiteral("g"), QStringLiteral("dp"),
                                   QStringLiteral("com")};
        for (int i = 0; i < names.size(); ++i) {
            pins.append(pin(names.at(i), names.at(i), QStringLiteral("passive"), -1.0 + 0.25 * i, 0.2, 1.05));
        }
        m_parts.append(makePart(QStringLiteral("seven_segment"), QStringLiteral("display"), PartKind::SevenSegment,
                                QStringLiteral("sevenseg"), QStringLiteral("coral"), 2.8, 3.9, pins,
                                {enumProp(QStringLiteral("color"), QStringLiteral("part.seven_segment.color"),
                                          {QStringLiteral("red"), QStringLiteral("green"), QStringLiteral("cyan"),
                                           QStringLiteral("amber")},
                                          QStringLiteral("red"))}));
    }

    // DC motor -------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("+"), QStringLiteral("+"), QStringLiteral("passive"), -0.5, 0.22, 0.0));
        pins.append(pin(QStringLiteral("-"), QStringLiteral("-"), QStringLiteral("passive"), 0.5, 0.22, 0.0));
        m_parts.append(makePart(QStringLiteral("dc_motor"), QStringLiteral("motion"), PartKind::DcMotor,
                                QStringLiteral("motor"), QStringLiteral("amber"), 1.9, 1.6, pins));
    }

    // Servo ----------------------------------------------------------------
    {
        QVector<PinDef> pins;
        pins.append(pin(QStringLiteral("VCC"), QStringLiteral("VCC"), QStringLiteral("passive"), -0.42, 0.22, 0.86));
        pins.append(pin(QStringLiteral("SIG"), QStringLiteral("SIG"), QStringLiteral("passive"), 0.0, 0.22, 0.86));
        pins.append(pin(QStringLiteral("GND"), QStringLiteral("GND"), QStringLiteral("passive"), 0.42, 0.22, 0.86));
        m_parts.append(makePart(QStringLiteral("servo"), QStringLiteral("motion"), PartKind::Servo,
                                QStringLiteral("servo"), QStringLiteral("cyan"), 2.0, 2.3, pins));
    }
}

void Catalog::buildBoards()
{
    m_boards.clear();

    const QStringList rightStm = {
        QStringLiteral("3V3"), QStringLiteral("GND1"), QStringLiteral("PA0"), QStringLiteral("PA1"),
        QStringLiteral("PA2"), QStringLiteral("PA3"), QStringLiteral("PA4"), QStringLiteral("PA5"),
        QStringLiteral("PA6"), QStringLiteral("PA7"), QStringLiteral("PB0"), QStringLiteral("PB1"),
        QStringLiteral("PB8"), QStringLiteral("PB9"), QStringLiteral("PC13"), QStringLiteral("GND2")};
    const QStringList leftStm = {
        QStringLiteral("5V"), QStringLiteral("GND3"), QStringLiteral("PB10"), QStringLiteral("PB11"),
        QStringLiteral("PB12"), QStringLiteral("PB13"), QStringLiteral("PB14"), QStringLiteral("PB15"),
        QStringLiteral("PA8"), QStringLiteral("PA9"), QStringLiteral("PA10"), QStringLiteral("PA11"),
        QStringLiteral("PA12"), QStringLiteral("PA15"), QStringLiteral("PC14"), QStringLiteral("PC15")};

    // STM32F103 Blue Pill --------------------------------------------------
    {
        BoardDef b;
        b.id = QStringLiteral("stm32f103-bluepill");
        b.nameKey = QStringLiteral("board.stm32f103-bluepill.name");
        b.descKey = QStringLiteral("board.stm32f103-bluepill.desc");
        b.mcu = QStringLiteral("STM32F103C8T6");
        b.family = QStringLiteral("STM32F1");
        b.arch = QStringLiteral("arm");
        b.core = QStringLiteral("Cortex-M3");
        b.profile = McuProfile::Stm32F103;
        b.clockHz = 72000000;
        b.flashBase = 0x08000000;
        b.flashSize = 64 * 1024;
        b.sramBase = 0x20000000;
        b.sramSize = 20 * 1024;
        b.size = QSizeF(8.6, 5.4);
        b.pcbColor = QStringLiteral("#16336f");
        b.pcbTexture = QStringLiteral("qrc:/resources/textures/pcb-bluepill.png");
        b.accent = QStringLiteral("#3b82f6");
        b.onboardLedPin = QStringLiteral("PC13");
        b.onboardLedActiveLow = true;
        b.defaultProject = QStringLiteral("stm32-blinky");
        b.builtinFirmware = QStringLiteral("stm32-blinky");
        b.tags = {QStringLiteral("ARM"), QStringLiteral("Cortex-M3"), QStringLiteral("72 MHz")};
        configureBoardPins(b, rightStm, leftStm, 0.55, 2.5, 0.48);
        m_boards.append(b);
    }

    // GD32VF103 Longan Nano ------------------------------------------------
    {
        BoardDef b;
        b.id = QStringLiteral("gd32vf103-longan");
        b.nameKey = QStringLiteral("board.gd32vf103-longan.name");
        b.descKey = QStringLiteral("board.gd32vf103-longan.desc");
        b.mcu = QStringLiteral("GD32VF103C8T6");
        b.family = QStringLiteral("GD32VF1");
        b.arch = QStringLiteral("riscv");
        b.core = QStringLiteral("RISC-V RV32I");
        b.profile = McuProfile::Gd32vf103;
        b.clockHz = 108000000;
        b.flashBase = 0x08000000;
        b.flashSize = 128 * 1024;
        b.sramBase = 0x20000000;
        b.sramSize = 32 * 1024;
        b.size = QSizeF(8.6, 5.4);
        b.pcbColor = QStringLiteral("#3d1c2c");
        b.pcbTexture = QStringLiteral("qrc:/resources/textures/pcb-gd32.png");
        b.accent = QStringLiteral("#f43f5e");
        b.defaultProject = QStringLiteral("gd32-blinky");
        b.builtinFirmware = QStringLiteral("gd32-blinky");
        b.tags = {QStringLiteral("RISC-V"), QStringLiteral("RV32I"), QStringLiteral("108 MHz")};
        configureBoardPins(b, rightStm, leftStm, 0.55, 2.5, 0.48);
        m_boards.append(b);
    }

    // Arduino Uno R3 (ATmega328P) ------------------------------------------
    {
        BoardDef b;
        b.id = QStringLiteral("arduino-uno");
        b.nameKey = QStringLiteral("board.arduino-uno.name");
        b.descKey = QStringLiteral("board.arduino-uno.desc");
        b.mcu = QStringLiteral("ATmega328P");
        b.family = QStringLiteral("AVR");
        b.arch = QStringLiteral("avr");
        b.core = QStringLiteral("AVR 8-bit");
        b.profile = McuProfile::Atmega328P;
        b.clockHz = 16000000;
        b.flashBase = 0;
        b.flashSize = 32 * 1024;
        b.sramBase = 0x0100;
        b.sramSize = 2 * 1024;
        b.size = QSizeF(9.8, 7.0);
        b.pcbColor = QStringLiteral("#0c5c63");
        b.pcbTexture = QStringLiteral("qrc:/resources/textures/pcb-uno.png");
        b.accent = QStringLiteral("#14b8a6");
        b.onboardLedPin = QStringLiteral("D13");
        b.onboardLedActiveLow = false;
        b.defaultProject = QStringLiteral("uno-counter");
        b.builtinFirmware = QStringLiteral("uno-counter");
        b.tags = {QStringLiteral("AVR"), QStringLiteral("ATmega328P"), QStringLiteral("16 MHz")};
        const QStringList rightUno = {
            QStringLiteral("D0"), QStringLiteral("D1"), QStringLiteral("D2"), QStringLiteral("GND1"),
            QStringLiteral("D3"), QStringLiteral("D4"), QStringLiteral("D5"), QStringLiteral("D6"),
            QStringLiteral("D7"), QStringLiteral("D8"), QStringLiteral("D9"), QStringLiteral("D10"),
            QStringLiteral("D11"), QStringLiteral("D12"), QStringLiteral("D13"), QStringLiteral("AREF")};
        const QStringList leftUno = {
            QStringLiteral("3V3"), QStringLiteral("5V"), QStringLiteral("GND2"), QStringLiteral("A0"),
            QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("A3"), QStringLiteral("A4"),
            QStringLiteral("A5"), QStringLiteral("RESET"), QStringLiteral("IOREF"), QStringLiteral("GND3")};
        configureBoardPins(b, rightUno, leftUno, 0.6, 3.0, 0.48);
        m_boards.append(b);
    }

    // RP2040 Pico ----------------------------------------------------------
    {
        BoardDef b;
        b.id = QStringLiteral("rp2040-pico");
        b.nameKey = QStringLiteral("board.rp2040-pico.name");
        b.descKey = QStringLiteral("board.rp2040-pico.desc");
        b.mcu = QStringLiteral("RP2040");
        b.family = QStringLiteral("RP2040");
        b.arch = QStringLiteral("arm");
        b.core = QStringLiteral("Cortex-M0+");
        b.profile = McuProfile::Rp2040;
        b.clockHz = 133000000;
        b.flashBase = 0x10000000;
        b.flashSize = 2 * 1024 * 1024;
        b.sramBase = 0x20000000;
        b.sramSize = 264 * 1024;
        b.size = QSizeF(8.2, 5.4);
        b.pcbColor = QStringLiteral("#14532d");
        b.pcbTexture = QStringLiteral("qrc:/resources/textures/pcb-pico.png");
        b.accent = QStringLiteral("#22c55e");
        b.defaultProject = QStringLiteral("pico-blinky");
        b.builtinFirmware = QStringLiteral("pico-blinky");
        b.tags = {QStringLiteral("ARM"), QStringLiteral("Cortex-M0+"), QStringLiteral("133 MHz")};
        const QStringList rightPico = {
            QStringLiteral("3V3"), QStringLiteral("GND1"), QStringLiteral("GP13"), QStringLiteral("GP14"),
            QStringLiteral("GP15"), QStringLiteral("GP16"), QStringLiteral("GP17"), QStringLiteral("GP18"),
            QStringLiteral("GP19"), QStringLiteral("GP20"), QStringLiteral("GP21"), QStringLiteral("GP22"),
            QStringLiteral("GP26"), QStringLiteral("GP27"), QStringLiteral("GP28"), QStringLiteral("VBUS")};
        const QStringList leftPico = {
            QStringLiteral("GP0"), QStringLiteral("GP1"), QStringLiteral("GP2"), QStringLiteral("GP3"),
            QStringLiteral("GP4"), QStringLiteral("GP5"), QStringLiteral("GP6"), QStringLiteral("GP7"),
            QStringLiteral("GP8"), QStringLiteral("GP9"), QStringLiteral("GP10"), QStringLiteral("GP11"),
            QStringLiteral("GP12"), QStringLiteral("GND2"), QStringLiteral("GND3"), QStringLiteral("RUN")};
        configureBoardPins(b, rightPico, leftPico, 0.55, 2.5, 0.48);
        m_boards.append(b);
    }
}

QVector3D pinWorldPosition(const PinDef& p, double x, double z, double yawDegrees)
{
    const double rad = qDegreesToRadians(yawDegrees);
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    const double rx = p.pos.x() * c + p.pos.z() * s;
    const double rz = -p.pos.x() * s + p.pos.z() * c;
    return QVector3D(float(x + rx), p.pos.y(), float(z + rz));
}

QVector3D partPinWorld(const PartDef& part, const QString& pinId, double x, double z, double yawDegrees)
{
    for (const auto& p : part.pins) {
        if (p.id == pinId)
            return pinWorldPosition(p, x, z, yawDegrees);
    }
    return QVector3D(float(x), 0.0f, float(z));
}

QVector3D boardPinWorld(const BoardDef& board, const QString& pinId, double x, double z, double yawDegrees)
{
    for (const auto& p : board.pins) {
        if (p.id == pinId)
            return pinWorldPosition(p, x, z, yawDegrees);
    }
    return QVector3D(float(x), 0.0f, float(z));
}

QVariantMap defaultProperties(const PartDef& part)
{
    QVariantMap map;
    for (const auto& prop : part.properties)
        map.insert(prop.key, prop.defaultValue);
    return map;
}

} // namespace swmcu::model
