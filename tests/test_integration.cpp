// SPDX-License-Identifier: MIT
//
// End-to-end integration checks: every bundled starter project is loaded into
// the real Machine with its real firmware image and exercised (boot, LED blink,
// button press, buzzer, potentiometer/ADC, traces, serial output).

#include "model/catalog.h"
#include "sim/firmware.h"
#include "sim/machine.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <cmath>
#include <cstdio>
#include <functional>

using namespace swmcu::model;
using namespace swmcu::sim;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const QString& label, const QString& detail = QString())
{
    ++g_checks;
    if (condition) {
        std::printf("  ok   %s\n", qPrintable(label));
    } else {
        ++g_failures;
        std::printf("  FAIL %s%s%s\n", qPrintable(label), detail.isEmpty() ? "" : " — ", qPrintable(detail));
    }
}

QJsonObject readJson(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

struct Demo {
    const char* name;
    const char* board;
    const char* example;
    const char* firmware;
    const char* banner;
    const char* ledComp;
    const char* buttonComp;
    const char* buzzerComp;
    const char* potComp;
    const char* potPin;
};

bool runDemo(const Demo& demo)
{
    std::printf("\n=== %s ===\n", demo.name);
    const BoardDef* board = Catalog::instance().board(QString::fromLatin1(demo.board));
    check(board != nullptr, "board exists", demo.board);
    if (!board)
        return false;

    QJsonObject project = readJson(QStringLiteral("examples/%1.swmcu").arg(demo.example));
    check(!project.isEmpty(), "example project loads", demo.example);
    if (project.isEmpty())
        return false;

    QFile fwFile(QStringLiteral("firmware/demos/%1/firmware.hex").arg(demo.firmware));
    check(fwFile.open(QIODevice::ReadOnly), "firmware image present");
    const QByteArray fwBytes = fwFile.readAll();
    const FirmwareImage image = parseFirmware(fwBytes, QStringLiteral("firmware.hex"),
                                              FlashLayout{board->flashBase, board->flashSize});
    check(image.valid, "firmware parses", image.errorKey + QStringLiteral(" ") + image.errorDetail);
    if (!image.valid)
        return false;
    check(image.totalBytes() > 0 && image.totalBytes() <= board->flashSize, "firmware fits flash",
          QString::number(image.totalBytes()));

    Machine machine;
    QString error;
    check(machine.configure(project, &image, &error), "machine configures", error);
    check(machine.hasFirmware(), "firmware loaded");
    check(machine.flashUsed() == image.totalBytes(), "flash usage matches image");

    QString serial;
    bool sawLedOn = false;
    bool sawLedOff = false;

    auto drain = [&]() {
        const QByteArray chunk = machine.takeSerial();
        if (!chunk.isEmpty())
            serial += QString::fromUtf8(chunk);
    };
    auto runMs = [&](int ms, const std::function<void()>& each = {}) {
        const uint64_t slice = std::max<uint64_t>(uint64_t(machine.clockHz()) / 1000u, 1000u);
        for (int i = 0; i < ms; ++i) {
            machine.runCycles(slice);
            drain();
            if (each)
                each();
            if (machine.isFaulted())
                break;
        }
    };
    auto ledOn = [&]() {
        return machine.deviceStates().value(QString::fromLatin1(demo.ledComp)).toMap().value(QStringLiteral("on")).toBool();
    };
    auto buzzerOn = [&]() {
        return machine.deviceStates().value(QString::fromLatin1(demo.buzzerComp)).toMap().value(QStringLiteral("on")).toBool();
    };

    // Boot and blink.
    runMs(1100, [&]() {
        if (ledOn())
            sawLedOn = true;
        else
            sawLedOff = true;
    });
    drain();
    check(!machine.isFaulted(), "no CPU fault after boot", machine.faultMessage());
    check(serial.contains(QString::fromLatin1(demo.banner)), "boot banner on UART",
          serial.left(160));
    check(sawLedOn && sawLedOff, "LED blinks while idle");

    // Press the button: LED is held on and the buzzer sounds.
    machine.setButtonPressed(QString::fromLatin1(demo.buttonComp), true);
    bool heldLed = false;
    bool heldBuzzer = false;
    runMs(350, [&]() {
        heldLed = heldLed || ledOn();
        heldBuzzer = heldBuzzer || buzzerOn();
    });
    drain();
    check(heldLed, "LED held on while button is pressed");
    check(heldBuzzer, "buzzer sounds while button is pressed");
    check(serial.contains(QStringLiteral("press"), Qt::CaseInsensitive), "press event logged",
          serial.right(200));

    // Release: buzzer stops and a release event is logged.
    machine.setButtonPressed(QString::fromLatin1(demo.buttonComp), false);
    runMs(90); // allow the firmware's debounce window to settle
    bool buzzerStayedOff = true;
    runMs(360, [&]() {
        if (buzzerOn())
            buzzerStayedOff = false;
    });
    drain();
    check(buzzerStayedOff, "buzzer silent after release");
    check(serial.contains(QStringLiteral("releas"), Qt::CaseInsensitive), "release event logged",
          serial.right(200));
    check(!machine.isFaulted(), "no CPU fault after interaction", machine.faultMessage());

    // Potentiometer -> ADC -> reported voltage / observed pin voltage.
    if (demo.potComp && demo.potComp[0] != '\0') {
        QJsonObject modified = project;
        QJsonArray comps = modified.value(QStringLiteral("components")).toArray();
        bool patched = false;
        for (int i = 0; i < comps.size(); ++i) {
            QJsonObject c = comps.at(i).toObject();
            if (c.value(QStringLiteral("id")).toString() == QString::fromLatin1(demo.potComp)) {
                QJsonObject props = c.value(QStringLiteral("props")).toObject();
                props.insert(QStringLiteral("value"), 0.9);
                c.insert(QStringLiteral("props"), props);
                comps[i] = c;
                patched = true;
            }
        }
        modified.insert(QStringLiteral("components"), comps);
        check(patched, "potentiometer component found");
        check(machine.applyCircuit(modified), "live circuit update applies");
        runMs(180);
        drain();
        double voltage = -1.0;
        const QVariantList pins = machine.pinStates();
        for (const QVariant& v : pins) {
            const QVariantMap p = v.toMap();
            if (p.value(QStringLiteral("id")).toString() == QString::fromLatin1(demo.potPin)) {
                voltage = p.value(QStringLiteral("voltage")).toDouble();
                break;
            }
        }
        check(std::fabs(voltage - 2.97) < 0.12, "potentiometer drives ADC pin to ~2.97 V",
              QStringLiteral("%1 V").arg(voltage, 0, 'f', 2));
        check(!machine.isFaulted(), "no CPU fault after ADC change", machine.faultMessage());
    }

    // Trace probes and firmware metadata.
    machine.sampleTraces();
    machine.sampleTraces();
    const QVariantList traces = machine.traces();
    check(traces.size() >= 2, "logic/analog probes discovered", QString::number(traces.size()));
    check(machine.firmwareSize() == image.totalBytes(), "firmware size reported");
    check(machine.pinStates().size() == board->pins.size(), "all board pins reported");
    return true;
}

void testFaultHandling()
{
    std::printf("\n=== fault handling ===\n");
    const BoardDef* board = Catalog::instance().board(QStringLiteral("stm32f103-bluepill"));
    QJsonObject project = readJson(QStringLiteral("examples/stm32-blinky.swmcu"));
    // Firmware with an undefined opcode at the reset vector (0xDE00) and a valid
    // stack pointer; the core must fault cleanly instead of looping.
    QByteArray bad(64, '\0');
    auto put32 = [&](int off, quint32 v) {
        bad[off] = char(v & 0xFF);
        bad[off + 1] = char((v >> 8) & 0xFF);
        bad[off + 2] = char((v >> 16) & 0xFF);
        bad[off + 3] = char((v >> 24) & 0xFF);
    };
    put32(0, 0x20005000u);
    put32(4, 0x08000009u);
    bad[8] = char(0x00);
    bad[9] = char(0xDE); // undefined 16-bit Thumb opcode
    const FirmwareImage image = parseFirmware(bad, QStringLiteral("bad.bin"), FlashLayout{board->flashBase, board->flashSize});
    check(image.valid, "synthetic bad firmware parses as BIN");
    Machine machine;
    QString error;
    check(machine.configure(project, &image, &error), "machine configures bad image", error);
    const uint64_t slice = std::max<uint64_t>(uint64_t(machine.clockHz()) / 1000u, 1000u);
    for (int i = 0; i < 50 && !machine.isFaulted(); ++i)
        machine.runCycles(slice);
    check(machine.isFaulted(), "undefined opcode faults cleanly");
    check(!machine.faultMessage().isEmpty(), "fault message populated", machine.faultMessage());
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    std::printf("swmcu integration checks\n");

    const Demo demos[] = {
        {"STM32 Blue Pill", "stm32f103-bluepill", "stm32-blinky", "stm32-blinky", "STM32F103 ready",
         "led", "btn", "buzzer", "pot", "PA1"},
        {"GD32VF103 Longan Nano", "gd32vf103-longan", "gd32-blinky", "gd32-blinky", "GD32VF103 ready",
         "led", "btn", "buzzer", "", ""},
        {"RP2040 Pico", "rp2040-pico", "pico-blinky", "pico-blinky", "RP2040 Pico ready",
         "led", "btn", "buzzer", "pot", "GP26"},
        {"Arduino Uno R3", "arduino-uno", "uno-counter", "uno-counter", "Arduino Uno ready",
         "led", "btn", "buzzer", "pot", "A0"},
    };
    for (const Demo& demo : demos)
        runDemo(demo);
    testFaultHandling();

    std::printf("\n%s: %d of %d checks passed\n", g_failures == 0 ? "PASS" : "FAIL", g_checks - g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
