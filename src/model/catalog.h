// SPDX-License-Identifier: MIT
#pragma once

#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QVector3D>

namespace swmcu::model {

enum class McuProfile {
    Stm32F103,
    Rp2040,
    Atmega328P,
    Gd32vf103,
};

enum class PartKind {
    Led,
    RgbLed,
    Resistor,
    Button,
    Buzzer,
    Potentiometer,
    SevenSegment,
    DcMotor,
    Servo,
    Photoresistor,
    TemperatureSensor,
};

struct PinDef {
    QString id;
    QString label;
    QString kind;        // gpio, power, analog, special, passive
    QString powerRole;   // 3v3, 5v, gnd, ""
    int port = -1;       // MCU port index (A=0, B=1, C=2, D=3) for STM32/GD32/AVR
    int bit = -1;        // MCU bit within port, or SIO GPIO number for RP2040
    int gpio = -1;       // RP2040 SIO GPIO number
    int adcChannel = -1; // ADC channel, -1 when not analog capable
    QVector3D pos;       // local position in cm (x right, y up, z towards viewer)
};

struct PropertyDef {
    QString key;
    QString labelKey;
    QString type; // enum, range, number
    QVariant defaultValue;
    double min = 0.0;
    double max = 0.0;
    double step = 0.0;
    QStringList options;
    QString unit;
};

struct PartDef {
    QString id;
    QString nameKey;
    QString descKey;
    QString category;
    PartKind kind;
    QString glyph;
    QString accentRole;
    QSizeF footprint;
    QVector<PinDef> pins;
    QVector<PropertyDef> properties;
};

struct BoardDef {
    QString id;
    QString nameKey;
    QString descKey;
    QString mcu;
    QString family;
    QString arch;   // arm, avr, riscv
    QString core;
    McuProfile profile = McuProfile::Stm32F103;
    quint32 clockHz = 0;
    quint32 flashBase = 0;
    quint32 flashSize = 0;
    quint32 sramBase = 0;
    quint32 sramSize = 0;
    QSizeF size;
    double thickness = 0.18;
    QString pcbColor;
    QString pcbTexture;
    QString accent;
    QString onboardLedPin;
    bool onboardLedActiveLow = false;
    QVector<PinDef> pins;
    QString defaultProject;
    QString builtinFirmware;
    QStringList tags;
};

class Catalog {
public:
    static const Catalog& instance();

    const QVector<BoardDef>& boards() const { return m_boards; }
    const QVector<PartDef>& parts() const { return m_parts; }

    const BoardDef* board(const QString& id) const;
    const PartDef* part(const QString& id) const;
    QStringList partCategories() const;

private:
    Catalog();
    void buildBoards();
    void buildParts();

    QVector<BoardDef> m_boards;
    QVector<PartDef> m_parts;
};

// World-space position (cm) of a pin after applying the component's yaw around
// the Y axis and its desk position. Qt Quick 3D uses a right-handed Y-up frame.
QVector3D pinWorldPosition(const PinDef& pin, double x, double z, double yawDegrees);
QVector3D partPinWorld(const PartDef& part, const QString& pinId, double x, double z, double yawDegrees);
QVector3D boardPinWorld(const BoardDef& board, const QString& pinId, double x, double z, double yawDegrees);
QVariantMap defaultProperties(const PartDef& part);

} // namespace swmcu::model
