// SPDX-License-Identifier: MIT
//
// Standalone tests for the ARM Cortex-M interpreter (src/sim/cpu_arm.cpp).
//
// The file is self-contained: it implements small mock buses, runs hand-built
// Thumb/Thumb-2 programs and executes the two demo firmware images
// (firmware/demos/stm32-blinky/firmware.hex and pico-blinky/firmware.hex)
// against register-level peripheral models.
//
// It is meant to be built outside the repository, in a temporary build
// directory, against src/sim/cpu_arm.cpp and Qt 6 Core (for example with
// CMake + Ninja and -DCMAKE_PREFIX_PATH=<qt-prefix>; the repository CMake
// build also picks tests/test_*.cpp up automatically when tests are enabled).
//
// The test binary locates firmware/demos/*/firmware.hex relative to the
// repository (via this source file's path or the current working directory)
// and skips the firmware run when the images are absent.

#include "sim/cpu_arm.h"

#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

using swmcu::sim::ArmCpu;
using swmcu::sim::Bus;

namespace {

// ---------------------------------------------------------------------------
// Minimal check framework
// ---------------------------------------------------------------------------

int g_checks = 0;
int g_failures = 0;
const char* g_currentTest = "";

void reportFailure(const char* file, int line, const std::string& message)
{
    ++g_failures;
    std::fprintf(stderr, "FAIL [%s] %s:%d: %s\n", g_currentTest, file, line, message.c_str());
}

void checkTrue(bool condition, const char* expression, const char* file, int line)
{
    ++g_checks;
    if (!condition) {
        reportFailure(file, line, std::string("expected true: ") + expression);
    }
}

void checkEqualU64(uint64_t actual, uint64_t expected, const char* expression, const char* file, int line)
{
    ++g_checks;
    if (actual != expected) {
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer), "%s: expected 0x%llx (%llu), got 0x%llx (%llu)", expression,
            static_cast<unsigned long long>(expected), static_cast<unsigned long long>(expected),
            static_cast<unsigned long long>(actual), static_cast<unsigned long long>(actual));
        reportFailure(file, line, buffer);
    }
}

void checkEqualStr(const std::string& actual, const std::string& expected, const char* expression,
                   const char* file, int line)
{
    ++g_checks;
    if (actual != expected) {
        reportFailure(file, line,
            std::string(expression) + ": expected \"" + expected + "\", got \"" + actual + "\"");
    }
}

void checkContains(const std::string& haystack, const std::string& needle, const char* file, int line)
{
    ++g_checks;
    if (haystack.find(needle) == std::string::npos) {
        reportFailure(file, line, "expected to find \"" + needle + "\" in output");
    }
}

#define CHECK(expr) checkTrue((expr), #expr, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) \
    checkEqualU64(static_cast<uint64_t>(actual), static_cast<uint64_t>(expected), #actual, __FILE__, __LINE__)
#define CHECK_NE(actual, expected) checkTrue((actual) != (expected), #actual " != " #expected, __FILE__, __LINE__)
#define CHECK_STR(actual, expected) checkEqualStr((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_CONTAINS(haystack, needle) checkContains((haystack), (needle), __FILE__, __LINE__)

struct TestScope {
    explicit TestScope(const char* name)
    {
        g_currentTest = name;
    }
};

// ---------------------------------------------------------------------------
// Memory helpers
// ---------------------------------------------------------------------------

bool inRange(uint32_t address, uint32_t base, size_t size)
{
    return address >= base && static_cast<size_t>(address - base) < size;
}

uint16_t readLe16(const uint8_t* bytes)
{
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

uint32_t readLe32(const uint8_t* bytes)
{
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8)
        | (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
}

void writeLe16(uint8_t* bytes, uint16_t value)
{
    bytes[0] = static_cast<uint8_t>(value & 0xFFu);
    bytes[1] = static_cast<uint8_t>(value >> 8);
}

void writeLe32(uint8_t* bytes, uint32_t value)
{
    bytes[0] = static_cast<uint8_t>(value & 0xFFu);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    bytes[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    bytes[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

// ---------------------------------------------------------------------------
// Intel HEX loader
// ---------------------------------------------------------------------------

bool loadIntelHexFile(const std::string& path, const std::function<void(uint32_t, uint8_t)>& sink)
{
    std::ifstream input(path);
    if (!input) {
        return false;
    }
    uint32_t upper = 0;
    bool sawEof = false;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (line[0] != ':' || line.size() < 11) {
            return false;
        }
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        };
        auto hexByte = [&](size_t offset) -> int {
            if (offset + 1 >= line.size()) {
                return -1;
            }
            const int high = nibble(line[offset]);
            const int low = nibble(line[offset + 1]);
            if (high < 0 || low < 0) {
                return -1;
            }
            return (high << 4) | low;
        };
        const int length = hexByte(1);
        const int address = (hexByte(3) << 8) | hexByte(5);
        const int type = hexByte(7);
        if (length < 0 || address < 0 || type < 0 || line.size() < static_cast<size_t>(11 + 2 * length)) {
            return false;
        }
        std::vector<uint8_t> data(static_cast<size_t>(length));
        int checksum = length + ((address >> 8) & 0xFF) + (address & 0xFF) + type;
        for (int index = 0; index < length; ++index) {
            const int value = hexByte(static_cast<size_t>(9 + 2 * index));
            if (value < 0) {
                return false;
            }
            data[static_cast<size_t>(index)] = static_cast<uint8_t>(value);
            checksum += value;
        }
        const int fileChecksum = hexByte(static_cast<size_t>(9 + 2 * length));
        if (fileChecksum < 0 || ((checksum + fileChecksum) & 0xFF) != 0) {
            return false;
        }
        if (type == 0) {
            for (int index = 0; index < length; ++index) {
                sink(upper + static_cast<uint32_t>(address + index), data[static_cast<size_t>(index)]);
            }
        } else if (type == 1) {
            sawEof = true;
            break;
        } else if (type == 4) {
            if (length != 2) {
                return false;
            }
            upper = (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16);
        } else if (type == 2) {
            if (length != 2) {
                return false;
            }
            upper = ((static_cast<uint32_t>(data[0]) << 8) | data[1]) << 4;
        } else if (type == 3 || type == 5) {
            // Start address records: not needed for a vector-table boot.
        } else {
            return false;
        }
    }
    return sawEof;
}

// ---------------------------------------------------------------------------
// Unit-test bus: flat flash and SRAM, no peripherals
// ---------------------------------------------------------------------------

class TestBus final : public Bus {
public:
    TestBus(uint32_t flashBase = 0x08000000u, size_t flashSize = 64u * 1024u, uint32_t ramBase = 0x20000000u,
            size_t ramSize = 20u * 1024u)
        : flashBase_(flashBase)
        , flash_(flashSize, 0u)
        , ramBase_(ramBase)
        , ram_(ramSize, 0u)
    {
    }

    uint32_t bootAddress() const override { return flashBase_; }

    uint8_t read8(uint32_t address, uint64_t) override
    {
        if (inRange(address, flashBase_, flash_.size())) {
            return flash_[address - flashBase_];
        }
        if (inRange(address, ramBase_, ram_.size())) {
            return ram_[address - ramBase_];
        }
        return 0u;
    }

    uint16_t read16(uint32_t address, uint64_t) override
    {
        uint8_t bytes[2] = { 0u, 0u };
        for (uint32_t index = 0; index < 2u; ++index) {
            bytes[index] = read8(address + index, 0u);
        }
        return readLe16(bytes);
    }

    uint32_t read32(uint32_t address, uint64_t) override
    {
        uint8_t bytes[4] = { 0u, 0u, 0u, 0u };
        for (uint32_t index = 0; index < 4u; ++index) {
            bytes[index] = read8(address + index, 0u);
        }
        return readLe32(bytes);
    }

    void write8(uint32_t address, uint8_t value, uint64_t) override
    {
        if (inRange(address, ramBase_, ram_.size())) {
            ram_[address - ramBase_] = value;
        }
    }

    void write16(uint32_t address, uint16_t value, uint64_t) override
    {
        uint8_t bytes[2];
        writeLe16(bytes, value);
        for (uint32_t index = 0; index < 2u; ++index) {
            write8(address + index, bytes[index], 0u);
        }
    }

    void write32(uint32_t address, uint32_t value, uint64_t) override
    {
        uint8_t bytes[4];
        writeLe32(bytes, value);
        for (uint32_t index = 0; index < 4u; ++index) {
            write8(address + index, bytes[index], 0u);
        }
    }

    uint16_t readProgram16(uint32_t address) override { return read16(address, 0u); }
    uint8_t readProgram8(uint32_t address) override { return read8(address, 0u); }

    bool isExecutable(uint32_t address) const override
    {
        return inRange(address, flashBase_, flash_.size()) || inRange(address, ramBase_, ram_.size());
    }

    void writeFlashByte(uint32_t address, uint8_t value)
    {
        if (inRange(address, flashBase_, flash_.size())) {
            flash_[address - flashBase_] = value;
        }
    }

    void writeFlash16(uint32_t address, uint16_t value)
    {
        uint8_t bytes[2];
        writeLe16(bytes, value);
        writeFlashByte(address, bytes[0]);
        writeFlashByte(address + 1u, bytes[1]);
    }

    void writeFlash32(uint32_t address, uint32_t value)
    {
        uint8_t bytes[4];
        writeLe32(bytes, value);
        for (uint32_t index = 0; index < 4u; ++index) {
            writeFlashByte(address + index, bytes[index]);
        }
    }

    uint32_t ramWord(uint32_t address) const
    {
        return readLe32(&ram_[address - ramBase_]);
    }

    void setRamWord(uint32_t address, uint32_t value)
    {
        writeLe32(&ram_[address - ramBase_], value);
    }

private:
    uint32_t flashBase_;
    std::vector<uint8_t> flash_;
    uint32_t ramBase_;
    std::vector<uint8_t> ram_;
};

// ---------------------------------------------------------------------------
// Demo machine: register-level model of the STM32F103 and RP2040 peripherals
// used by the demo firmware, plus the flash/RAM map and an Intel HEX loader.
// ---------------------------------------------------------------------------

class DemoBus final : public Bus {
public:
    enum class Target { Stm32, Pico };

    explicit DemoBus(Target target)
        : target_(target)
    {
        if (target_ == Target::Stm32) {
            flashBase_ = 0x08000000u;
            flashSize_ = 64u * 1024u;
            ramSize_ = 20u * 1024u;
        } else {
            flashBase_ = 0x10000000u;
            flashSize_ = 2048u * 1024u;
            ramSize_ = 264u * 1024u;
        }
        flash_.assign(flashSize_, 0u);
        ram_.assign(ramSize_, 0u);
    }

    // External inputs for the demo circuit.
    bool buttonPressed = false;
    uint32_t potAdc = 2048u;

    // Results observed by the test.
    std::string uartTx;
    std::vector<uint32_t> unmappedReads;
    std::vector<uint32_t> unmappedWrites;
    uint32_t flashWrites = 0u;
    uint32_t imageOutOfRange = 0u;

    // Register state exposed for configuration checks.
    struct GpioState {
        uint32_t crl = 0u;
        uint32_t crh = 0u;
        uint32_t odr = 0u;
    };
    GpioState gpioA;
    GpioState gpioB;
    GpioState gpioC;
    uint32_t usart1Brr = 0u;
    uint32_t usart1Cr1 = 0u;
    uint32_t adc1Sqr3 = 0u;
    uint32_t adc1Cr2 = 0u;
    uint32_t sioOut = 0u;
    uint32_t sioOe = 0u;
    uint32_t ioBank0Ctrl[32] = {};
    uint32_t padsBank0[30] = {};
    uint32_t uart0Ibrd = 0u;
    uint32_t uart0Fbrd = 0u;
    uint32_t uart0LcrH = 0u;
    uint32_t uart0Cr = 0u;

    bool loadHex(const std::string& path)
    {
        return loadIntelHexFile(path, [this](uint32_t address, uint8_t value) {
            if (inRange(address, flashBase_, flash_.size())) {
                flash_[address - flashBase_] = value;
            } else if (inRange(address, ramBase_, ram_.size())) {
                ram_[address - ramBase_] = value;
            } else {
                ++imageOutOfRange;
            }
        });
    }

    void injectUartByte(char c)
    {
        if (target_ == Target::Stm32) {
            usart1Rx_.push_back(c);
        } else {
            uart0Rx_.push_back(c);
        }
    }

    bool ledOn() const
    {
        if (target_ == Target::Stm32) {
            return (gpioA.odr & (1u << 5)) != 0u;
        }
        return ((sioOut & sioOe) & (1u << 15)) != 0u;
    }

    bool buzzerOn() const
    {
        if (target_ == Target::Stm32) {
            return (gpioB.odr & (1u << 8)) != 0u;
        }
        return ((sioOut & sioOe) & (1u << 13)) != 0u;
    }

    bool statusLedOn() const
    {
        // PC13 is active low: on when the output bit is 0.
        return ((gpioC.odr >> 13) & 1u) == 0u;
    }

    uint32_t bootAddress() const override { return flashBase_; }

    uint8_t read8(uint32_t address, uint64_t cycles) override
    {
        if (inRange(address, flashBase_, flash_.size())) {
            return flash_[address - flashBase_];
        }
        if (inRange(address, ramBase_, ram_.size())) {
            return ram_[address - ramBase_];
        }
        const uint32_t word = readPeripheral32(address & ~3u, cycles);
        return static_cast<uint8_t>(word >> ((address & 3u) * 8u));
    }

    uint16_t read16(uint32_t address, uint64_t cycles) override
    {
        if (inRange(address, flashBase_, flash_.size()) || inRange(address, ramBase_, ram_.size())) {
            uint8_t bytes[2] = { read8(address, cycles), read8(address + 1u, cycles) };
            return readLe16(bytes);
        }
        const uint32_t word = readPeripheral32(address & ~3u, cycles);
        return static_cast<uint16_t>(word >> ((address & 3u) * 8u));
    }

    uint32_t read32(uint32_t address, uint64_t cycles) override
    {
        if (inRange(address, flashBase_, flash_.size()) || inRange(address, ramBase_, ram_.size())) {
            uint8_t bytes[4] = { read8(address, cycles), read8(address + 1u, cycles), read8(address + 2u, cycles),
                read8(address + 3u, cycles) };
            return readLe32(bytes);
        }
        return readPeripheral32(address, cycles);
    }

    void write8(uint32_t address, uint8_t value, uint64_t cycles) override
    {
        uint32_t aligned = address & ~3u;
        uint32_t word = read32(aligned, cycles);
        const uint32_t shift = (address & 3u) * 8u;
        word = (word & ~(0xFFu << shift)) | (static_cast<uint32_t>(value) << shift);
        write32(aligned, word, cycles);
    }

    void write16(uint32_t address, uint16_t value, uint64_t cycles) override
    {
        uint32_t aligned = address & ~3u;
        uint32_t word = read32(aligned, cycles);
        const uint32_t shift = (address & 3u) * 8u;
        word = (word & ~(0xFFFFu << shift)) | (static_cast<uint32_t>(value) << shift);
        write32(aligned, word, cycles);
    }

    void write32(uint32_t address, uint32_t value, uint64_t cycles) override
    {
        if (inRange(address, flashBase_, flash_.size())) {
            ++flashWrites;
            return;
        }
        if (inRange(address, ramBase_, ram_.size())) {
            uint8_t bytes[4];
            writeLe32(bytes, value);
            for (uint32_t index = 0; index < 4u; ++index) {
                ram_[address - ramBase_ + index] = bytes[index];
            }
            return;
        }
        if (!writePeripheral32(address, value, cycles)) {
            if (unmappedWrites.size() < 16u) {
                unmappedWrites.push_back(address);
            }
        }
    }

    uint16_t readProgram16(uint32_t address) override { return read16(address, 0u); }
    uint8_t readProgram8(uint32_t address) override { return read8(address, 0u); }

    bool isExecutable(uint32_t address) const override
    {
        return inRange(address, flashBase_, flash_.size());
    }

private:
    static bool inRange(uint32_t address, uint32_t base, size_t size)
    {
        return address >= base && static_cast<size_t>(address - base) < size;
    }

    // --- SysTick -----------------------------------------------------------

    void systickSync(uint64_t cycles)
    {
        if ((systickCtrl_ & 1u) != 0u) {
            const uint64_t period = static_cast<uint64_t>(systickLoad_) + 1u;
            const uint64_t elapsed = cycles - systickSyncedAt_;
            const uint64_t total = static_cast<uint64_t>(systickVal_) + elapsed;
            if (total >= period) {
                systickCountFlag_ = true;
            }
            systickVal_ = static_cast<uint32_t>(total % period);
        }
        systickSyncedAt_ = cycles;
    }

    uint32_t systickReadCtrl(uint64_t cycles)
    {
        systickSync(cycles);
        uint32_t value = systickCtrl_ & 0x7u;
        if (systickCountFlag_) {
            value |= 0x10000u;
            systickCountFlag_ = false;
        }
        return value;
    }

    uint32_t systickReadVal(uint64_t cycles)
    {
        systickSync(cycles);
        return systickVal_;
    }

    void systickWrite(uint32_t offset, uint32_t value, uint64_t cycles)
    {
        systickSync(cycles);
        switch (offset) {
        case 0x00u:
            systickCtrl_ = value & 0x7u;
            break;
        case 0x04u:
            systickLoad_ = value & 0xFFFFFFu;
            break;
        case 0x08u:
            systickVal_ = value & 0xFFFFFFu;
            systickCountFlag_ = false;
            break;
        default:
            break;
        }
    }

    // --- STM32 GPIO --------------------------------------------------------

    GpioState* stm32Gpio(uint32_t address)
    {
        if (address >= 0x40010800u && address < 0x40010818u) {
            return &gpioA;
        }
        if (address >= 0x40010C00u && address < 0x40010C18u) {
            return &gpioB;
        }
        if (address >= 0x40011000u && address < 0x40011018u) {
            return &gpioC;
        }
        return nullptr;
    }

    uint32_t gpioRead(GpioState& gpio, uint32_t offset)
    {
        switch (offset) {
        case 0x00u:
            return gpio.crl;
        case 0x04u:
            return gpio.crh;
        case 0x08u: { // IDR: outputs read back ODR; PA0 is pulled up and grounded by the button.
            uint32_t value = gpio.odr & 0xFFFFu;
            if (&gpio == &gpioA && (gpio.crl & 0xFu) == 0x8u && buttonPressed) {
                value &= ~1u;
            }
            return value;
        }
        case 0x0Cu:
            return gpio.odr;
        default:
            return 0u;
        }
    }

    void gpioWrite(GpioState& gpio, uint32_t offset, uint32_t value)
    {
        switch (offset) {
        case 0x00u:
            gpio.crl = value;
            break;
        case 0x04u:
            gpio.crh = value;
            break;
        case 0x0Cu:
            gpio.odr = value & 0xFFFFu;
            break;
        case 0x10u: // BSRR: low half sets, high half resets
            gpio.odr = (gpio.odr | (value & 0xFFFFu)) & ~(value >> 16);
            gpio.odr &= 0xFFFFu;
            break;
        case 0x14u: // BRR
            gpio.odr &= ~value;
            gpio.odr &= 0xFFFFu;
            break;
        default:
            break;
        }
    }

    // --- Pico SIO / IO_BANK0 / PADS_BANK0 ----------------------------------

    uint32_t sioInput() const
    {
        uint32_t value = sioOut;
        // GP14 is configured as a pulled-up input and the button shorts it to GND.
        if ((padsBank0[14] & (1u << 3)) != 0u) {
            if (buttonPressed) {
                value &= ~(1u << 14);
            } else {
                value |= (1u << 14);
            }
        }
        return value;
    }

    // --- UART helpers ------------------------------------------------------

    bool usart1RxAvailable() const { return usart1RxPos_ < usart1Rx_.size(); }
    bool uart0RxAvailable() const { return uart0RxPos_ < uart0Rx_.size(); }

    // --- Peripheral read/write dispatch ------------------------------------

    uint32_t readPeripheral32(uint32_t address, uint64_t cycles)
    {
        if (address >= 0xE000E010u && address <= 0xE000E01Cu) {
            switch (address) {
            case 0xE000E010u:
                return systickReadCtrl(cycles);
            case 0xE000E014u:
                return systickLoad_;
            case 0xE000E018u:
                return systickReadVal(cycles);
            default:
                return 0u;
            }
        }
        if (target_ == Target::Stm32) {
            if (address >= 0x40013800u && address < 0x40013810u) {
                switch (address - 0x40013800u) {
                case 0x00u:
                    return 0xC0u | (usart1RxAvailable() ? 0x20u : 0u); // TXE | TC | RXNE
                case 0x04u:
                    if (usart1RxAvailable()) {
                        return static_cast<uint8_t>(usart1Rx_[usart1RxPos_++]);
                    }
                    return 0u;
                case 0x08u:
                    return usart1Brr;
                case 0x0Cu:
                    return usart1Cr1;
                default:
                    return 0u;
                }
            }
            if (GpioState* gpio = stm32Gpio(address)) {
                return gpioRead(*gpio, address & 0x1Cu);
            }
            if (address >= 0x40012400u && address < 0x40012450u) {
                switch (address - 0x40012400u) {
                case 0x00u:
                    return adc1Eoc_ ? 0x2u : 0u;
                case 0x08u:
                    return adc1Cr2;
                case 0x34u:
                    return adc1Sqr3;
                case 0x4Cu: {
                    const uint32_t value = adc1Dr_;
                    adc1Eoc_ = false;
                    return value;
                }
                default:
                    return 0u;
                }
            }
        } else {
            if (address >= 0xD0000000u && address < 0xD0000030u) {
                switch (address - 0xD0000000u) {
                case 0x04u:
                    return sioInput();
                case 0x10u:
                    return sioOut;
                case 0x20u:
                    return sioOe;
                default:
                    return 0u;
                }
            }
            if (address >= 0x40014000u && address < 0x40014100u) {
                const uint32_t offset = address - 0x40014000u;
                if (offset >= 4u && ((offset - 4u) % 8u) == 0u && (offset - 4u) / 8u < 32u) {
                    return ioBank0Ctrl[(offset - 4u) / 8u];
                }
                return 0u;
            }
            if (address >= 0x4001C000u && address < 0x4001C07Cu) {
                const uint32_t offset = address - 0x4001C000u;
                if (offset == 0u) {
                    return padsVoltage_;
                }
                if (offset >= 4u && ((offset - 4u) % 4u) == 0u && (offset - 4u) / 4u < 30u) {
                    return padsBank0[(offset - 4u) / 4u];
                }
                return 0u;
            }
            if (address >= 0x40034000u && address < 0x40034034u) {
                switch (address - 0x40034000u) {
                case 0x00u:
                    if (uart0RxAvailable()) {
                        return static_cast<uint8_t>(uart0Rx_[uart0RxPos_++]);
                    }
                    return 0u;
                case 0x18u:
                    return (uart0RxAvailable() ? 0u : (1u << 4)); // RXFE when empty, TXFF always clear
                case 0x24u:
                    return uart0Ibrd;
                case 0x28u:
                    return uart0Fbrd;
                case 0x2Cu:
                    return uart0LcrH;
                case 0x30u:
                    return uart0Cr;
                default:
                    return 0u;
                }
            }
            if (address >= 0x4004C000u && address < 0x4004C008u) {
                switch (address - 0x4004C000u) {
                case 0x00u:
                    return picoAdcCs_ | (picoAdcReady_ ? 0x100u : 0u);
                case 0x04u: {
                    const uint32_t value = picoAdcResult_;
                    picoAdcReady_ = false;
                    return value;
                }
                default:
                    return 0u;
                }
            }
        }
        if (unmappedReads.size() < 16u) {
            unmappedReads.push_back(address);
        }
        return 0u;
    }

    bool writePeripheral32(uint32_t address, uint32_t value, uint64_t cycles)
    {
        if (address >= 0xE000E010u && address <= 0xE000E01Cu) {
            systickWrite(address - 0xE000E010u, value, cycles);
            return true;
        }
        if (target_ == Target::Stm32) {
            if (address >= 0x40013800u && address < 0x40013810u) {
                switch (address - 0x40013800u) {
                case 0x04u:
                    uartTx.push_back(static_cast<char>(value & 0xFFu));
                    break;
                case 0x08u:
                    usart1Brr = value;
                    break;
                case 0x0Cu:
                    usart1Cr1 = value;
                    break;
                default:
                    break;
                }
                return true;
            }
            if (GpioState* gpio = stm32Gpio(address)) {
                gpioWrite(*gpio, address & 0x1Cu, value);
                return true;
            }
            if (address >= 0x40012400u && address < 0x40012450u) {
                switch (address - 0x40012400u) {
                case 0x08u:
                    adc1Cr2 = value;
                    if ((value & 1u) != 0u && (value & (1u << 22)) != 0u) {
                        adc1Eoc_ = true;
                        adc1Dr_ = potAdc & 0xFFFu;
                    }
                    break;
                case 0x34u:
                    adc1Sqr3 = value;
                    break;
                default:
                    break;
                }
                return true;
            }
        } else {
            if (address >= 0xD0000000u && address < 0xD0000030u) {
                switch (address - 0xD0000000u) {
                case 0x10u:
                    sioOut = value;
                    break;
                case 0x14u:
                    sioOut |= value;
                    break;
                case 0x18u:
                    sioOut &= ~value;
                    break;
                case 0x1Cu:
                    sioOut ^= value;
                    break;
                case 0x20u:
                    sioOe = value;
                    break;
                case 0x24u:
                    sioOe |= value;
                    break;
                case 0x28u:
                    sioOe &= ~value;
                    break;
                case 0x2Cu:
                    sioOe ^= value;
                    break;
                default:
                    break;
                }
                sioOut &= 0x3FFFFFFFu;
                sioOe &= 0x3FFFFFFFu;
                return true;
            }
            if (address >= 0x40014000u && address < 0x40014100u) {
                const uint32_t offset = address - 0x40014000u;
                if (offset >= 4u && ((offset - 4u) % 8u) == 0u && (offset - 4u) / 8u < 32u) {
                    ioBank0Ctrl[(offset - 4u) / 8u] = value;
                }
                return true;
            }
            if (address >= 0x4001C000u && address < 0x4001C07Cu) {
                const uint32_t offset = address - 0x4001C000u;
                if (offset == 0u) {
                    padsVoltage_ = value;
                } else if (offset >= 4u && ((offset - 4u) % 4u) == 0u && (offset - 4u) / 4u < 30u) {
                    padsBank0[(offset - 4u) / 4u] = value;
                }
                return true;
            }
            if (address >= 0x40034000u && address < 0x40034034u) {
                switch (address - 0x40034000u) {
                case 0x00u:
                    uartTx.push_back(static_cast<char>(value & 0xFFu));
                    break;
                case 0x24u:
                    uart0Ibrd = value;
                    break;
                case 0x28u:
                    uart0Fbrd = value;
                    break;
                case 0x2Cu:
                    uart0LcrH = value;
                    break;
                case 0x30u:
                    uart0Cr = value;
                    break;
                default:
                    break;
                }
                return true;
            }
            if (address >= 0x4004C000u && address < 0x4004C008u) {
                if ((address - 0x4004C000u) == 0x00u) {
                    picoAdcCs_ = value & ~0x100u;
                    if ((value & 1u) != 0u && (value & (1u << 3)) != 0u) {
                        picoAdcReady_ = true;
                        picoAdcResult_ = potAdc & 0xFFFu;
                    }
                }
                return true;
            }
        }
        return false;
    }

    Target target_;
    uint32_t flashBase_ = 0u;
    uint32_t flashSize_ = 0u;
    uint32_t ramBase_ = 0x20000000u;
    uint32_t ramSize_ = 0u;
    std::vector<uint8_t> flash_;
    std::vector<uint8_t> ram_;

    // SysTick registers.
    uint32_t systickLoad_ = 0u;
    uint32_t systickVal_ = 0u;
    uint32_t systickCtrl_ = 0u;
    bool systickCountFlag_ = false;
    uint64_t systickSyncedAt_ = 0u;

    // USART1 / UART0 receive queues.
    std::vector<char> usart1Rx_;
    size_t usart1RxPos_ = 0u;
    std::vector<char> uart0Rx_;
    size_t uart0RxPos_ = 0u;

    // ADC1 state.
    bool adc1Eoc_ = false;
    uint32_t adc1Dr_ = 0u;

    // Pico ADC state.
    bool picoAdcReady_ = false;
    uint32_t picoAdcCs_ = 0u;
    uint32_t picoAdcResult_ = 0u;
    uint32_t padsVoltage_ = 0u;
};

// ---------------------------------------------------------------------------
// Thumb encoding helpers for unit tests
// ---------------------------------------------------------------------------

constexpr uint32_t kBootBase = 0x08000000u;
constexpr uint32_t kCodeBase = kBootBase + 8u;

// APSR flag bits inside the xPSR nibble (bits 31..28).
constexpr uint32_t kN = 8u;
constexpr uint32_t kZ = 4u;
constexpr uint32_t kC = 2u;
constexpr uint32_t kV = 1u;

// ARM condition codes used by the tests.
constexpr uint32_t kCondEq = 0u;
constexpr uint32_t kCondNe = 1u;

// 16-bit Thumb instruction encoders.
constexpr uint16_t tMovsImm(uint32_t rd, uint32_t imm8)
{
    return static_cast<uint16_t>(0x2000u | ((rd & 7u) << 8) | (imm8 & 0xFFu));
}
constexpr uint16_t tCmpImm(uint32_t rn, uint32_t imm8)
{
    return static_cast<uint16_t>(0x2800u | ((rn & 7u) << 8) | (imm8 & 0xFFu));
}
constexpr uint16_t tAddsImm8(uint32_t rd, uint32_t imm8)
{
    return static_cast<uint16_t>(0x3000u | ((rd & 7u) << 8) | (imm8 & 0xFFu));
}
constexpr uint16_t tSubsImm8(uint32_t rd, uint32_t imm8)
{
    return static_cast<uint16_t>(0x3800u | ((rd & 7u) << 8) | (imm8 & 0xFFu));
}
constexpr uint16_t tAddsReg(uint32_t rd, uint32_t rn, uint32_t rm)
{
    return static_cast<uint16_t>(0x1800u | ((rm & 7u) << 6) | ((rn & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tSubsReg(uint32_t rd, uint32_t rn, uint32_t rm)
{
    return static_cast<uint16_t>(0x1A00u | ((rm & 7u) << 6) | ((rn & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tAddsImm3(uint32_t rd, uint32_t rn, uint32_t imm3)
{
    return static_cast<uint16_t>(0x1C00u | ((imm3 & 7u) << 6) | ((rn & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tSubsImm3(uint32_t rd, uint32_t rn, uint32_t imm3)
{
    return static_cast<uint16_t>(0x1E00u | ((imm3 & 7u) << 6) | ((rn & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tLslsImm(uint32_t rd, uint32_t rm, uint32_t imm5)
{
    return static_cast<uint16_t>(((imm5 & 0x1Fu) << 6) | ((rm & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tLsrsImm(uint32_t rd, uint32_t rm, uint32_t imm5)
{
    return static_cast<uint16_t>(0x0800u | ((imm5 & 0x1Fu) << 6) | ((rm & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tAsrsImm(uint32_t rd, uint32_t rm, uint32_t imm5)
{
    return static_cast<uint16_t>(0x1000u | ((imm5 & 0x1Fu) << 6) | ((rm & 7u) << 3) | (rd & 7u));
}
constexpr uint16_t tAlu(uint32_t op, uint32_t rdn, uint32_t rm)
{
    return static_cast<uint16_t>(0x4000u | ((op & 0xFu) << 6) | ((rm & 7u) << 3) | (rdn & 7u));
}
constexpr uint16_t tMovHigh(uint32_t rd, uint32_t rm)
{
    return static_cast<uint16_t>(0x4600u | (((rd >> 3) & 1u) << 7) | ((rm & 0xFu) << 3) | (rd & 7u));
}
constexpr uint16_t tAddHigh(uint32_t rd, uint32_t rm)
{
    return static_cast<uint16_t>(0x4400u | (((rd >> 3) & 1u) << 7) | ((rm & 0xFu) << 3) | (rd & 7u));
}
constexpr uint16_t tCmpHigh(uint32_t rn, uint32_t rm)
{
    return static_cast<uint16_t>(0x4500u | (((rn >> 3) & 1u) << 7) | ((rm & 0xFu) << 3) | (rn & 7u));
}
constexpr uint16_t tBx(uint32_t rm)
{
    return static_cast<uint16_t>(0x4700u | ((rm & 0xFu) << 3));
}
constexpr uint16_t tBlx(uint32_t rm)
{
    return static_cast<uint16_t>(0x4780u | ((rm & 0xFu) << 3));
}
constexpr uint16_t tPush(uint32_t regs, bool lr)
{
    return static_cast<uint16_t>(0xB400u | (lr ? 0x100u : 0u) | (regs & 0xFFu));
}
constexpr uint16_t tPop(uint32_t regs, bool pc)
{
    return static_cast<uint16_t>(0xBC00u | (pc ? 0x100u : 0u) | (regs & 0xFFu));
}
constexpr uint16_t tStrImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x6000u | (((offset / 4u) & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tLdrImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x6800u | (((offset / 4u) & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tStrbImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x7000u | ((offset & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tLdrbImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x7800u | ((offset & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tStrhImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x8000u | (((offset / 2u) & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tLdrhImm(uint32_t rt, uint32_t rn, uint32_t offset)
{
    return static_cast<uint16_t>(0x8800u | (((offset / 2u) & 0x1Fu) << 6) | ((rn & 7u) << 3) | (rt & 7u));
}
constexpr uint16_t tStrSp(uint32_t rt, uint32_t offset)
{
    return static_cast<uint16_t>(0x9000u | ((rt & 7u) << 8) | ((offset / 4u) & 0xFFu));
}
constexpr uint16_t tLdrSp(uint32_t rt, uint32_t offset)
{
    return static_cast<uint16_t>(0x9800u | ((rt & 7u) << 8) | ((offset / 4u) & 0xFFu));
}
constexpr uint16_t tAddSp(uint32_t imm)
{
    return static_cast<uint16_t>(0xB000u | ((imm / 4u) & 0x7Fu));
}
constexpr uint16_t tSubSp(uint32_t imm)
{
    return static_cast<uint16_t>(0xB080u | ((imm / 4u) & 0x7Fu));
}
constexpr uint16_t tAddRdSp(uint32_t rd, uint32_t imm)
{
    return static_cast<uint16_t>(0xA800u | ((rd & 7u) << 8) | ((imm / 4u) & 0xFFu));
}
constexpr uint16_t tAdr(uint32_t rd, uint32_t imm)
{
    return static_cast<uint16_t>(0xA000u | ((rd & 7u) << 8) | ((imm / 4u) & 0xFFu));
}
constexpr uint16_t tLdrLiteral(uint32_t rt, uint32_t imm)
{
    return static_cast<uint16_t>(0x4800u | ((rt & 7u) << 8) | ((imm / 4u) & 0xFFu));
}
constexpr uint16_t tStmia(uint32_t rn, uint32_t regs)
{
    return static_cast<uint16_t>(0xC000u | ((rn & 7u) << 8) | (regs & 0xFFu));
}
constexpr uint16_t tLdmia(uint32_t rn, uint32_t regs)
{
    return static_cast<uint16_t>(0xC800u | ((rn & 7u) << 8) | (regs & 0xFFu));
}
constexpr uint16_t tIt(uint32_t cond, uint32_t mask)
{
    return static_cast<uint16_t>(0xBF00u | ((cond & 0xFu) << 4) | (mask & 0xFu));
}

constexpr uint16_t tNop = 0xBF00u;
constexpr uint16_t tWfi = 0xBF30u;
constexpr uint16_t tBxLr = 0x4770u;
constexpr uint16_t tSelfLoop = 0xE7FEu; // b .

// 16-bit branches, given the instruction address and the target address.
uint16_t encB(uint32_t from, uint32_t target)
{
    const int32_t offset = static_cast<int32_t>(target - (from + 4u));
    return static_cast<uint16_t>(0xE000u | ((static_cast<uint32_t>(offset) >> 1) & 0x7FFu));
}

uint16_t encBcc(uint32_t from, uint32_t target, uint32_t cond)
{
    const int32_t offset = static_cast<int32_t>(target - (from + 4u));
    return static_cast<uint16_t>(0xD000u | ((cond & 0xFu) << 8) | ((static_cast<uint32_t>(offset) >> 1) & 0xFFu));
}

uint16_t encCbz(uint32_t from, uint32_t target, uint32_t rn, bool nonZero)
{
    const int32_t offset = static_cast<int32_t>(target - (from + 4u));
    const uint32_t raw = static_cast<uint32_t>(offset) & 0x7Fu;
    const uint32_t i = (raw >> 6) & 1u;
    const uint32_t imm5 = (raw >> 1) & 0x1Fu;
    return static_cast<uint16_t>(0xB100u | (nonZero ? 0x800u : 0u) | (i << 9) | (rn & 7u) | (imm5 << 3));
}

// 32-bit branch encoders (B.W, B<cond>.W and BL).
void appendBranchW(std::vector<uint16_t>& words, uint32_t from, uint32_t target, uint16_t secondBase)
{
    const int32_t offset = static_cast<int32_t>(target - (from + 4u));
    const uint32_t v = static_cast<uint32_t>(offset) & 0x1FFFFFFu;
    const uint32_t s = (v >> 24) & 1u;
    const uint32_t i1 = (v >> 23) & 1u;
    const uint32_t i2 = (v >> 22) & 1u;
    const uint32_t imm10 = (v >> 12) & 0x3FFu;
    const uint32_t imm11 = (v >> 1) & 0x7FFu;
    const uint32_t j1 = (i1 ^ s) ^ 1u;
    const uint32_t j2 = (i2 ^ s) ^ 1u;
    words.push_back(static_cast<uint16_t>(0xF000u | (s << 10) | imm10));
    words.push_back(static_cast<uint16_t>(secondBase | (j1 << 13) | (j2 << 11) | imm11));
}

void appendBccW(std::vector<uint16_t>& words, uint32_t from, uint32_t target, uint32_t cond)
{
    const int32_t offset = static_cast<int32_t>(target - (from + 4u));
    const uint32_t v = static_cast<uint32_t>(offset) & 0x1FFFFFu;
    const uint32_t s = (v >> 20) & 1u;
    const uint32_t j2 = (v >> 19) & 1u;
    const uint32_t j1 = (v >> 18) & 1u;
    const uint32_t imm6 = (v >> 12) & 0x3Fu;
    const uint32_t imm11 = (v >> 1) & 0x7FFu;
    words.push_back(static_cast<uint16_t>(0xF000u | (s << 10) | ((cond & 0xFu) << 6) | imm6));
    words.push_back(static_cast<uint16_t>(0x8000u | (j1 << 13) | (j2 << 11) | imm11));
}

void appendMovImm32(std::vector<uint16_t>& words, uint32_t rd, uint32_t imm16, bool top)
{
    const uint32_t imm4 = (imm16 >> 12) & 0xFu;
    const uint32_t i = (imm16 >> 11) & 1u;
    const uint32_t imm3 = (imm16 >> 8) & 7u;
    const uint32_t imm8 = imm16 & 0xFFu;
    words.push_back(static_cast<uint16_t>((top ? 0xF2C0u : 0xF240u) | (i << 10) | imm4));
    words.push_back(static_cast<uint16_t>((imm3 << 12) | ((rd & 0xFu) << 8) | imm8));
}

// Collects Thumb halfwords and computes branch targets from word indices.
class CodeBuilder {
public:
    explicit CodeBuilder(uint32_t startAddress)
        : start_(startAddress)
    {
    }

    uint32_t address() const { return start_ + static_cast<uint32_t>(words_.size() * 2u); }
    uint32_t addressOf(size_t wordIndex) const { return start_ + static_cast<uint32_t>(wordIndex * 2u); }
    size_t mark() const { return words_.size(); }

    CodeBuilder& i16(uint16_t value)
    {
        words_.push_back(value);
        return *this;
    }
    CodeBuilder& i32(uint16_t hw1, uint16_t hw2)
    {
        words_.push_back(hw1);
        words_.push_back(hw2);
        return *this;
    }
    CodeBuilder& movw(uint32_t rd, uint32_t imm16)
    {
        appendMovImm32(words_, rd, imm16, false);
        return *this;
    }
    CodeBuilder& movt(uint32_t rd, uint32_t imm16)
    {
        appendMovImm32(words_, rd, imm16, true);
        return *this;
    }
    CodeBuilder& word(uint32_t value)
    {
        words_.push_back(static_cast<uint16_t>(value & 0xFFFFu));
        words_.push_back(static_cast<uint16_t>(value >> 16));
        return *this;
    }
    CodeBuilder& bTo(uint32_t target)
    {
        words_.push_back(encB(address(), target));
        return *this;
    }
    CodeBuilder& bccTo(uint32_t target, uint32_t cond)
    {
        words_.push_back(encBcc(address(), target, cond));
        return *this;
    }
    CodeBuilder& cbzTo(uint32_t target, uint32_t rn, bool nonZero = false)
    {
        words_.push_back(encCbz(address(), target, rn, nonZero));
        return *this;
    }
    CodeBuilder& b32To(uint32_t target)
    {
        appendBranchW(words_, address(), target, 0x9000u);
        return *this;
    }
    CodeBuilder& bcc32To(uint32_t target, uint32_t cond)
    {
        appendBccW(words_, address(), target, cond);
        return *this;
    }
    CodeBuilder& blTo(uint32_t target)
    {
        appendBranchW(words_, address(), target, 0xD000u);
        return *this;
    }
    CodeBuilder& padTo(uint32_t targetAddress)
    {
        while (address() < targetAddress) {
            words_.push_back(tNop);
        }
        return *this;
    }
    CodeBuilder& selfLoop()
    {
        words_.push_back(tSelfLoop);
        return *this;
    }

    const std::vector<uint16_t>& words() const { return words_; }

private:
    uint32_t start_;
    std::vector<uint16_t> words_;
};

void loadProgram(TestBus& bus, const std::vector<uint16_t>& code, uint32_t sp = 0x20005000u)
{
    bus.writeFlash32(kBootBase, sp);
    bus.writeFlash32(kBootBase + 4u, kCodeBase | 1u);
    for (size_t index = 0; index < code.size(); ++index) {
        bus.writeFlash16(kCodeBase + static_cast<uint32_t>(index * 2u), code[index]);
    }
}

void resetWithCode(ArmCpu& cpu, TestBus& bus, const std::vector<uint16_t>& code, uint32_t sp = 0x20005000u)
{
    loadProgram(bus, code, sp);
    cpu.reset(bus);
}

// Reads architectural state through debugState(), which also exercises the
// inspector interface used by the UI.
uint32_t stateValue(const ArmCpu& cpu, const char* key)
{
    return cpu.debugState().value(QString::fromLatin1(key)).toUInt();
}

uint32_t regValue(const ArmCpu& cpu, uint32_t index)
{
    return cpu.debugState().value(QStringLiteral("r%1").arg(index)).toUInt();
}

uint32_t spValue(const ArmCpu& cpu)
{
    return stateValue(cpu, "sp");
}

uint32_t lrValue(const ArmCpu& cpu)
{
    return stateValue(cpu, "lr");
}

uint32_t nzcv(const ArmCpu& cpu)
{
    return (stateValue(cpu, "xpsr") >> 28) & 0xFu;
}

// ---------------------------------------------------------------------------
// Unit tests
// ---------------------------------------------------------------------------

void testResetVector()
{
    TestScope scope("reset vector");
    {
        TestBus bus;
        bus.writeFlash32(kBootBase, 0x20005000u);
        bus.writeFlash32(kBootBase + 4u, kBootBase + 0x11u); // 0x08000011: odd, bit 0 must be ignored
        bus.writeFlash16(kBootBase + 0x10u, tMovsImm(0, 42));
        bus.writeFlash16(kBootBase + 0x12u, tNop);
        ArmCpu cpu;
        cpu.reset(bus);
        CHECK(!cpu.faulted());
        CHECK(!cpu.halted());
        CHECK_EQ(cpu.pc(), 0x08000010u);
        CHECK_EQ(cpu.cycles(), 0u);

        const QVariantMap state = cpu.debugState();
        CHECK_EQ(state.size(), 18);
        for (int index = 0; index < 13; ++index) {
            CHECK(state.contains(QStringLiteral("r%1").arg(index)));
            CHECK_EQ(state.value(QStringLiteral("r%1").arg(index)).toUInt(), 0u);
        }
        CHECK_EQ(state.value("sp").toUInt(), 0x20005000u);
        CHECK_EQ(state.value("lr").toUInt(), 0xFFFFFFFFu);
        CHECK_EQ(state.value("pc").toUInt(), 0x08000010u);
        CHECK_EQ(state.value("xpsr").toUInt(), 0x01000000u); // Thumb bit only
        CHECK_EQ(state.value("cycles").toULongLong(), 0u);

        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(regValue(cpu, 0), 42u);
        CHECK_EQ(nzcv(cpu), 0u);
        CHECK_EQ(cpu.pc(), 0x08000012u);
        CHECK_EQ(cpu.cycles(), 1u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.pc(), 0x08000014u);
    }
    {
        // Reset handler outside the executable region: fault during reset.
        TestBus bus;
        bus.writeFlash32(kBootBase, 0x20005000u);
        bus.writeFlash32(kBootBase + 4u, 0x30000001u);
        ArmCpu cpu;
        cpu.reset(bus);
        CHECK(cpu.faulted());
        CHECK(!cpu.halted());
        CHECK_EQ(cpu.pc(), 0x30000000u);
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "unmapped address 0x30000000");
        CHECK_EQ(cpu.run(100), 0u);
        CHECK_EQ(cpu.cycles(), 0u);
    }
    {
        // Misaligned initial stack pointer.
        TestBus bus;
        bus.writeFlash32(kBootBase, 0x20005002u);
        bus.writeFlash32(kBootBase + 4u, kCodeBase | 1u);
        ArmCpu cpu;
        cpu.reset(bus);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "not word-aligned");
        CHECK_EQ(cpu.run(10), 0u);
    }
    {
        // reset() clears faults, halt state and the cycle counter.
        TestBus good;
        loadProgram(good, { tMovsImm(0, 7), tNop });
        TestBus bad;
        bad.writeFlash32(kBootBase, 0x20005000u);
        bad.writeFlash32(kBootBase + 4u, 0x30000001u);
        ArmCpu cpu;
        cpu.reset(bad);
        CHECK(cpu.faulted());
        cpu.reset(good);
        CHECK(!cpu.faulted());
        CHECK_EQ(cpu.faultMessage().size(), 0);
        CHECK_EQ(cpu.cycles(), 0u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(regValue(cpu, 0), 7u);
    }
}

void testArithmeticAndFlags()
{
    TestScope scope("arithmetic and flags");
    {
        // ADD/SUB forms and the CMP zero result.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 200));
        c.i16(tMovsImm(1, 100));
        c.i16(tAddsReg(2, 0, 1));    // 300
        c.i16(tAddsImm3(3, 0, 7));   // 207
        c.i16(tSubsImm3(4, 3, 7));   // 200
        c.i16(tAddsReg(5, 4, 1));    // 200 + 100 = 300
        c.i16(tSubsReg(6, 5, 1));    // 200
        c.i16(tCmpImm(6, 200));      // 0 -> Z=1, C=1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(8), 8u);
        CHECK_EQ(regValue(cpu, 2), 300u);
        CHECK_EQ(regValue(cpu, 3), 207u);
        CHECK_EQ(regValue(cpu, 4), 200u);
        CHECK_EQ(regValue(cpu, 5), 300u);
        CHECK_EQ(regValue(cpu, 6), 200u);
        CHECK_EQ(nzcv(cpu), kZ | kC);
    }
    {
        // Signed overflow: 0x7FFFFFFF + 1 = 0x80000000 (N=1, V=1, C=0).
        CodeBuilder c(kCodeBase);
        c.movw(0, 0xFFFF);
        c.movt(0, 0x7FFF);
        c.i16(tAddsImm8(0, 1));
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(regValue(cpu, 0), 0x80000000u);
        CHECK_EQ(nzcv(cpu), kN | kV);
    }
    {
        // Carry out: 0xFFFFFFFF + 1 = 0 (C=1, Z=1).
        CodeBuilder c(kCodeBase);
        c.movw(0, 0xFFFF);
        c.movt(0, 0xFFFF);
        c.i16(tAddsImm8(0, 1));
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(regValue(cpu, 0), 0u);
        CHECK_EQ(nzcv(cpu), kZ | kC);
    }
    {
        // CMP borrow: 1 - 2 = -1 (N=1, C=0).
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tCmpImm(0, 2));
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(nzcv(cpu), kN);
    }
    {
        // SBCS with borrow in: 0 - 0 - 1 = 0xFFFFFFFF.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 3));
        c.i16(tMovsImm(1, 5));
        c.i16(tSubsReg(0, 0, 1)); // 3 - 5 = -2, C=0
        c.i16(tMovsImm(2, 0));    // MOVS preserves C and V
        c.i16(tAlu(6, 2, 2));     // SBCS r2, r2: 0 - 0 - 1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(regValue(cpu, 0), 0xFFFFFFFEu);
        CHECK_EQ(regValue(cpu, 2), 0xFFFFFFFFu);
        CHECK_EQ(nzcv(cpu), kN);
    }
    {
        // ADCS with carry in: 1 + 1 + 1 = 3.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tMovsImm(1, 1));
        c.i16(tSubsReg(2, 1, 1)); // 0, C=1
        c.i16(tAlu(5, 0, 1));     // ADCS r0, r1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(4), 4u);
        CHECK_EQ(regValue(cpu, 0), 3u);
        CHECK_EQ(regValue(cpu, 2), 0u);
        CHECK_EQ(nzcv(cpu), 0u);
    }
    {
        // LSL/LSR immediate shifts and carry.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0001);
        c.movt(0, 0x8000); // 0x80000001
        c.i16(tLslsImm(0, 0, 1)); // 0x00000002, C=1
        c.i16(tLsrsImm(0, 0, 1)); // 0x00000001, C=0
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(regValue(cpu, 0), 2u);
        CHECK_EQ(nzcv(cpu), kC);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(regValue(cpu, 0), 1u);
        CHECK_EQ(nzcv(cpu), 0u);
    }
    {
        // ROR by register and LSL by register.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tAlu(7, 0, 0)); // RORS r0, r0 -> 0x80000000, C=1, N=1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(regValue(cpu, 0), 0x80000000u);
        CHECK_EQ(nzcv(cpu), kN | kC);
    }
    {
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tMovsImm(1, 31));
        c.i16(tAlu(2, 0, 1)); // LSLS r0, r1 -> 1 << 31, C=0
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(3), 3u);
        CHECK_EQ(regValue(cpu, 0), 0x80000000u);
        CHECK_EQ(nzcv(cpu), kN);
    }
    {
        // Immediate LSR/ASR #32 (encoded with a zero imm5).
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x8000);
        c.movt(0, 0x8000); // 0x80008000
        c.i16(tLsrsImm(1, 0, 0)); // LSR #32 -> 0, C=bit31=1
        c.i16(tAsrsImm(2, 0, 0)); // ASR #32 -> 0xFFFFFFFF, C=1, N=1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(regValue(cpu, 1), 0u);
        CHECK_EQ(regValue(cpu, 2), 0xFFFFFFFFu);
        CHECK_EQ(nzcv(cpu), kN | kC);
    }
    {
        // ASR of a negative value.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x8000);
        c.movt(0, 0x8000); // 0x80008000
        c.i16(tAsrsImm(1, 0, 4)); // 0xF8000800, C=0, N=1
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(regValue(cpu, 1), 0xF8000800u);
        CHECK_EQ(nzcv(cpu), kN);
    }
    {
        // Logical ALU block, MVN and NEG.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0x0F));
        c.i16(tMovsImm(1, 0x33));
        c.i16(tAlu(0, 0, 1));  // ANDS -> 0x03
        c.i16(tAlu(12, 0, 1)); // ORRS -> 0x33
        c.i16(tAlu(1, 0, 1));  // EORS -> 0x00
        c.i16(tAlu(15, 2, 1)); // MVNS r2, r1 -> 0xFFFFFFCC
        c.i16(tAlu(9, 3, 1));  // NEGS r3, r1 -> 0xFFFFFFCD, C=0
        c.i16(tMovsImm(6, 0xFF));
        c.i16(tAlu(14, 6, 1)); // BICS r6, r1 -> 0xCC
        c.i16(tAlu(8, 0, 1));  // TST r0, r1 -> 0, Z=1, C/V unchanged
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(10), 10u);
        CHECK_EQ(regValue(cpu, 0), 0u);
        CHECK_EQ(regValue(cpu, 1), 0x33u);
        CHECK_EQ(regValue(cpu, 2), 0xFFFFFFCCu);
        CHECK_EQ(regValue(cpu, 3), 0xFFFFFFCDu);
        CHECK_EQ(regValue(cpu, 6), 0xCCu);
        CHECK_EQ(nzcv(cpu), kZ);
    }
    {
        // CMN overflow: 0x80000000 + 0x80000000 = 0, C=1, V=1, Z=1.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0000);
        c.movt(0, 0x8000);
        c.i16(tAlu(11, 0, 0)); // CMN r0, r0
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(5), 5u);
        CHECK_EQ(nzcv(cpu), kZ | kC | kV);
    }
    {
        // MULS sets N and Z but preserves C and V.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(3, 0x7F));
        c.i16(tLslsImm(3, 3, 24)); // 0x7F000000
        c.i16(tAddsReg(4, 3, 3));  // 0xFE000000 -> N=1, V=1
        c.i16(tMovsImm(0, 6));
        c.i16(tMovsImm(1, 7));     // MOVS preserves V
        c.i16(tAlu(13, 0, 1));     // MULS r0, r1, r0 -> 42
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(regValue(cpu, 0), 42u);
        CHECK_EQ(nzcv(cpu), kV);
    }
    {
        // High-register MOV/ADD/CMP.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 5));
        c.i16(tMovHigh(8, 0)); // mov r8, r0
        c.i16(tMovsImm(1, 7));
        c.i16(tAddHigh(8, 1)); // r8 = 12, flags unchanged
        c.i16(tAddHigh(9, 8)); // r9 = 12
        c.i16(tCmpHigh(8, 1)); // 12 - 7 = 5 -> flags 0
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(regValue(cpu, 8), 12u);
        CHECK_EQ(regValue(cpu, 9), 12u);
        CHECK_EQ(nzcv(cpu), kC); // 12 - 7 = 5 with no borrow
    }
    {
        // High-register ADD/MOV do not touch the flags.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(1, 5));
        c.i16(tMovsImm(0, 0)); // Z=1
        c.i16(tMovHigh(8, 1)); // no flags
        c.i16(tAddHigh(8, 0)); // no flags
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(4), 4u);
        CHECK_EQ(regValue(cpu, 8), 5u);
        CHECK_EQ(nzcv(cpu), kZ);
    }
}

void testBranchesAndCalls()
{
    TestScope scope("branches and calls");
    {
        // BNE loop: sum 1..5.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 5));
        c.i16(tMovsImm(1, 0));
        const size_t loop = c.mark();
        c.i16(tAddsReg(1, 1, 0));
        c.i16(tSubsImm8(0, 1));
        c.bccTo(c.addressOf(loop), kCondNe);
        c.i16(tMovsImm(2, 0x42));
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(30), 30u);
        CHECK_EQ(regValue(cpu, 0), 0u);
        CHECK_EQ(regValue(cpu, 1), 15u);
        CHECK_EQ(regValue(cpu, 2), 0x42u);
    }
    {
        // BL sets LR with the Thumb bit; BX LR returns.
        CodeBuilder c(kCodeBase);
        const uint32_t funcAddress = kCodeBase + 10u;
        c.i16(tMovsImm(0, 10));       // +0
        const uint32_t blAddress = c.address();
        c.blTo(funcAddress);          // +2..+5
        c.i16(tAddsImm8(0, 1));       // +6
        c.selfLoop();                 // +8
        c.padTo(funcAddress);         // +10: func
        c.i16(tAddsImm8(0, 2));       // +10
        c.i16(tBxLr);                 // +12
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(1), 1u);              // movs
        CHECK_EQ(cpu.pc(), blAddress);
        CHECK_EQ(cpu.run(3), 3u);              // BL
        CHECK_EQ(cpu.pc(), funcAddress);
        CHECK_EQ(lrValue(cpu), (blAddress + 4u) | 1u);
        CHECK_EQ(cpu.run(20), 20u);
        CHECK_EQ(regValue(cpu, 0), 13u);
        CHECK_EQ(cpu.pc(), kCodeBase + 8u);
        CHECK_EQ(lrValue(cpu), (blAddress + 4u) | 1u);
    }
    {
        // BLX Rm sets LR to the following instruction and branches to Rm & ~1.
        CodeBuilder c(kCodeBase);
        const uint32_t funcAddress = kCodeBase + 16u;
        c.movw(3, funcAddress | 1u);
        c.movt(3, (funcAddress | 1u) >> 16);
        const uint32_t blxAddress = c.address();
        c.i16(tBlx(3));
        c.i16(tAddsImm8(0, 1));
        c.selfLoop();
        c.padTo(funcAddress);
        c.i16(tMovsImm(0, 0x55));
        c.i16(tBxLr);
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u); // movw 2 + movt 2 + blx 2
        CHECK_EQ(cpu.pc(), funcAddress);
        CHECK_EQ(lrValue(cpu), (blxAddress + 2u) | 1u);
        CHECK_EQ(cpu.run(20), 20u);
        CHECK_EQ(regValue(cpu, 0), 0x56u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
    }
    {
        // ADD PC, Rm: target = (instruction address + 4) + Rm, bit 0 ignored.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(3, 4));      // +0
        c.i16(tAddHigh(15, 3));     // +2: add pc, r3 -> +10
        c.i16(tMovsImm(0, 0xEE));   // +4: skipped
        c.i16(tNop);                // +6
        c.i16(tNop);                // +8
        c.i16(tMovsImm(0, 0x55));   // +10
        c.selfLoop();               // +12
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(4), 4u);
        CHECK_EQ(regValue(cpu, 0), 0x55u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
    }
    {
        // MOV PC, Rm branches to Rm & ~1.
        CodeBuilder c(kCodeBase);
        const uint32_t targetAddress = kCodeBase + 12u;
        c.movw(3, targetAddress);
        c.movt(3, targetAddress >> 16);
        c.i16(tMovHigh(15, 3));     // +8: mov pc, r3
        c.i16(tMovsImm(0, 0xEE));   // +10: skipped
        c.i16(tMovsImm(0, 0x55));   // +12: target
        c.selfLoop();               // +14
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(7), 7u); // movw 2 + movt 2 + mov pc 2 + movs 1
        CHECK_EQ(regValue(cpu, 0), 0x55u);
        CHECK_EQ(cpu.pc(), targetAddress + 2u);
    }
    {
        // CBZ taken, CBZ not taken, CBNZ taken.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));
        c.cbzTo(kCodeBase + 6u, 0u); // +2: taken, skips +4
        c.i16(tMovsImm(1, 0xEE));
        c.i16(tMovsImm(1, 0x11));     // +6
        c.cbzTo(kCodeBase + 12u, 1u); // +8: r1 != 0 -> not taken
        c.i16(tMovsImm(2, 0x22));     // +10
        c.i16(tMovsImm(2, 0x33));     // +12
        c.selfLoop();                 // +14
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(20) >= 20u);
        CHECK_EQ(regValue(cpu, 1), 0x11u);
        CHECK_EQ(regValue(cpu, 2), 0x33u);
    }
    {
        // CBNZ taken.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.cbzTo(kCodeBase + 6u, 0u, true); // CBNZ r0, +6
        c.i16(tMovsImm(1, 0xEE));
        c.i16(tMovsImm(1, 0x33)); // +6
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(10) >= 10u);
        CHECK_EQ(regValue(cpu, 1), 0x33u);
    }
    {
        // 32-bit Bcc.W (not taken / taken) and B.W across a 0x1000 gap.
        CodeBuilder c(kCodeBase);
        const uint32_t farAddress = kCodeBase + 0x1000u;
        c.bcc32To(kCodeBase + 8u, kCondEq); // +0..3: Z=0 -> not taken
        c.b32To(farAddress);                // +4..7: B.W far
        c.i16(tMovsImm(0, 0xEE));           // +8: not executed
        c.selfLoop();
        c.padTo(farAddress);
        c.i16(tMovsImm(0, 0x55));           // far+0
        c.bcc32To(farAddress + 8u, kCondNe); // far+2: Z=0 -> taken
        c.i16(tMovsImm(0, 0xEE));           // far+6: skipped
        c.i16(tAddsImm8(0, 1));             // far+8
        c.selfLoop();                       // far+10
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        // bcc.W not taken 2, B.W taken 3, movs 1, bcc.W taken 3, adds 1 = 10.
        CHECK_EQ(cpu.run(10), 10u);
        CHECK_EQ(regValue(cpu, 0), 0x56u);
        CHECK_EQ(cpu.pc(), farAddress + 10u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), farAddress + 10u);
    }
}

void testItBlocks()
{
    TestScope scope("IT blocks");
    {
        // IT EQ: single slot executes when Z=1.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));      // Z=1
        c.i16(tIt(kCondEq, 0x8u));  // it eq
        c.i16(tMovsImm(1, 1));      // executed
        c.i16(tMovsImm(2, 0));      // Z=1
        c.i16(tIt(kCondEq, 0x8u));  // it eq
        c.i16(tMovsImm(1, 2));      // executed -> r1 = 2
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 1), 2u);
    }
    {
        // IT NE with Z=1: slot is skipped.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));       // Z=1
        c.i16(tIt(kCondNe, 0x8u));   // it ne
        c.i16(tMovsImm(1, 0xEE));    // skipped, flags unchanged
        c.i16(tMovsImm(2, 0x33));    // executed
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(4), 4u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 1), 0u);
        CHECK_EQ(regValue(cpu, 2), 0x33u);
    }
    {
        // ITE EQ with Z=1: first slot executes, second (NE) is skipped.
        // MOV.W does not change flags, so the slot conditions stay stable.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));        // Z=1
        c.i16(tIt(kCondEq, 0xCu));    // ite eq
        c.i32(0xF04Fu, 0x0102u);      // mov.w r1, #2 (executes, flags unchanged)
        c.i32(0xF04Fu, 0x0103u);      // mov.w r1, #3 (skipped, NE false)
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 1), 2u);
    }
    {
        // ITE EQ with Z=0: first slot skipped, second (NE) executes.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));        // Z=0
        c.i16(tIt(kCondEq, 0xCu));    // ite eq
        c.i32(0xF04Fu, 0x0102u);      // mov.w r1, #2 (skipped)
        c.i32(0xF04Fu, 0x0103u);      // mov.w r1, #3 (executes)
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(6), 6u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 1), 3u);
    }
    {
        // ITTTT NE skipped while Z=1, then ITTT EQ executes three ADD.W
        // instructions (which do not modify flags).
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));        // Z=1
        c.i16(tIt(kCondNe, 0xFu));    // itttt ne: four skipped 32-bit adds
        c.i32(0xF102u, 0x0201u);      // add.w r2, r2, #1
        c.i32(0xF102u, 0x0202u);      // add.w r2, r2, #2
        c.i32(0xF102u, 0x0203u);      // add.w r2, r2, #3
        c.i32(0xF102u, 0x0204u);      // add.w r2, r2, #4
        c.i16(tIt(kCondEq, 0x2u));    // ittt eq: three executed 32-bit adds
        c.i32(0xF103u, 0x0301u);      // add.w r3, r3, #1
        c.i32(0xF103u, 0x0301u);
        c.i32(0xF103u, 0x0301u);      // r3 = 3
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(17), 17u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 2), 0u);
        CHECK_EQ(regValue(cpu, 3), 3u);
    }
    {
        // A 32-bit instruction in a passing IT slot executes; in a failing
        // slot it is skipped but still costs 2 cycles.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0));        // Z=1
        c.i16(tIt(kCondEq, 0x8u));    // it eq
        c.movw(4, 0x1234);            // executed -> r4 = 0x1234
        c.i16(tIt(kCondNe, 0x8u));    // it ne (Z still 1)
        c.movw(5, 0x1234);            // skipped -> r5 = 0, 2 cycles
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(7), 7u); // 1 + 1 + 2 + 1 + 2
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 4), 0x1234u);
        CHECK_EQ(regValue(cpu, 5), 0u);
    }
}

void testStackAndMemory()
{
    TestScope scope("stack and memory");
    {
        // BL + PUSH {r7, lr} + POP {r7, pc}: callee-saved register and return.
        const uint32_t funcAddress = kCodeBase + 14u;
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));      // +0
        c.i16(tMovsImm(1, 2));      // +2
        c.i16(tMovsImm(7, 0x33));   // +4
        const uint32_t blAddress = c.address(); // +6
        c.blTo(funcAddress);        // +6..+9
        c.i16(tAddsReg(0, 0, 7));   // +10: 3 + 0x33 = 0x36
        c.selfLoop();               // +12
        c.padTo(funcAddress);       // +14
        c.i16(tPush(0x80u, true));  // push {r7, lr}
        c.i16(tMovsImm(7, 0x77));
        c.i16(tAddsReg(0, 0, 1));
        c.i16(tPop(0x80u, true));   // pop {r7, pc}
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(13), 13u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
        CHECK_EQ(regValue(cpu, 0), 0x36u);
        CHECK_EQ(regValue(cpu, 7), 0x33u);
        CHECK_EQ(lrValue(cpu), (blAddress + 4u) | 1u);
        CHECK_EQ(spValue(cpu), 0x20005000u);
        CHECK_EQ(bus.ramWord(0x20004FF8u), 0x33u);
        CHECK_EQ(bus.ramWord(0x20004FFCu), (blAddress + 4u) | 1u);
    }
    {
        // PUSH/POP ordering: pushed registers pop back in the same order.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tMovsImm(1, 2));
        c.i16(tMovsImm(2, 3));
        c.i16(tMovsImm(3, 4));
        c.i16(tPush(0x0Fu, false)); // push {r0-r3}
        c.i16(tPop(0xF0u, false));  // pop {r4-r7}
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(8), 8u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 4), 1u);
        CHECK_EQ(regValue(cpu, 5), 2u);
        CHECK_EQ(regValue(cpu, 6), 3u);
        CHECK_EQ(regValue(cpu, 7), 4u);
        CHECK_EQ(spValue(cpu), 0x20005000u);
    }
    {
        // 32-bit STMDB/LDMIA (PUSH.W/POP.W) with high registers and LR.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.movw(8, 0x1234);
        c.movt(8, 0x5678); // r8 = 0x56781234
        c.movw(9, 0x00AB);
        c.i32(0xF04Fu, 0x0A11u); // mov.w r10, #0x11
        c.i32(0xE92Du, 0x4700u); // stmdb sp!, {r8, r9, r10, lr}
        c.i16(tMovsImm(8, 0));
        c.i16(tMovsImm(9, 0));
        c.i16(tMovsImm(10, 0));
        c.i32(0xE8BDu, 0x0F00u); // ldmia.w sp!, {r8, r9, r10, r11}
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(18), 18u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 8), 0x56781234u);
        CHECK_EQ(regValue(cpu, 9), 0xABu);
        CHECK_EQ(regValue(cpu, 10), 0x11u);
        CHECK_EQ(regValue(cpu, 11), 0xFFFFFFFFu); // saved LR
        CHECK_EQ(spValue(cpu), 0x20005000u);
        CHECK_EQ(bus.ramWord(0x20004FF0u), 0x56781234u);
        CHECK_EQ(bus.ramWord(0x20004FF4u), 0xABu);
        CHECK_EQ(bus.ramWord(0x20004FF8u), 0x11u);
        CHECK_EQ(bus.ramWord(0x20004FFCu), 0xFFFFFFFFu);
    }
    {
        // SP-relative store/load, ADD Rd, SP and ADD/SUB SP.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0x2A));
        c.i16(tSubSp(8));
        c.i16(tStrSp(0, 4));
        c.i16(tLdrSp(1, 4));
        c.i16(tAddRdSp(2, 8));
        c.i16(tAddSp(8));
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(8), 8u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 1), 0x2Au);
        CHECK_EQ(regValue(cpu, 2), 0x20005000u);
        CHECK_EQ(spValue(cpu), 0x20005000u);
        CHECK_EQ(bus.ramWord(0x20004FFCu), 0x2Au);
    }
}

void testLoadStoreWidths()
{
    TestScope scope("load/store widths");
    {
        // 16-bit immediate and register-offset loads/stores, including signed loads.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0100);
        c.movt(0, 0x2000); // r0 = 0x20000100
        c.movw(1, 0xABCD);
        c.movt(1, 0x1234); // r1 = 0x1234ABCD
        c.i16(tStrImm(1, 0, 0));  // [0x20000100] = r1
        c.i16(tLdrImm(2, 0, 0));  // r2 = r1
        c.i16(tStrImm(1, 0, 4));  // [0x20000104] = r1
        c.i16(tLdrImm(3, 0, 4));  // r3 = r1 (later overwritten)
        c.i16(tStrbImm(1, 0, 9)); // [0x20000109] = 0xCD
        c.i16(tLdrbImm(4, 0, 9)); // r4 = 0xCD (later overwritten)
        c.movw(5, 0x81E5);        // r5 = 0x81E5
        c.i16(tStrhImm(5, 0, 10)); // [0x2000010A] = 0x81E5
        c.i16(tLdrhImm(6, 0, 10)); // r6 = 0x81E5 (later overwritten)
        c.i32(0xF9B0u, 0x700Au);  // ldrsh.w r7, [r0, #10] -> 0xFFFF81E5
        c.i16(tMovsImm(5, 10));   // byte offset
        c.i16(0x5744u);           // ldrsb r4, [r0, r5] -> 0xFFFFFFE5
        c.i16(0x5F46u);           // ldrsh r6, [r0, r5] -> 0xFFFF81E5
        c.i16(0x5943u);           // ldr r3, [r0, r5] unaligned -> 0x000081E5
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 2), 0x1234ABCDu);
        CHECK_EQ(regValue(cpu, 3), 0x000081E5u);
        CHECK_EQ(regValue(cpu, 4), 0xFFFFFFE5u);
        CHECK_EQ(regValue(cpu, 5), 10u);
        CHECK_EQ(regValue(cpu, 6), 0xFFFF81E5u);
        CHECK_EQ(regValue(cpu, 7), 0xFFFF81E5u);
        CHECK_EQ(bus.ramWord(0x20000100u), 0x1234ABCDu);
        CHECK_EQ(bus.ramWord(0x20000104u), 0x1234ABCDu);
        CHECK_EQ(bus.ramWord(0x20000108u), 0x81E5CD00u);
        CHECK_EQ(bus.ramWord(0x2000010Cu), 0u);
    }
    {
        // 32-bit STR.W/LDR.W: positive/negative offsets, writeback, shifted
        // register offsets and signed byte/halfword loads.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0100);
        c.movt(0, 0x2000); // r0 = 0x20000100
        c.movw(1, 0xBEEF);
        c.movt(1, 0xDEAD); // r1 = 0xDEADBEEF
        c.i32(0xF8C0u, 0x1008u); // str.w r1, [r0, #8]
        c.i32(0xF8D0u, 0x2008u); // ldr.w r2, [r0, #8]
        c.i32(0xF840u, 0x1C08u); // str.w r1, [r0, #-8]
        c.i32(0xF850u, 0x3C08u); // ldr.w r3, [r0, #-8]
        c.i32(0xF840u, 0x1F04u); // str.w r1, [r0, #4]!  (r0 = 0x20000104)
        c.i32(0xF850u, 0x4B04u); // ldr.w r4, [r0], #4   (r0 = 0x20000108)
        c.movw(6, 0x0100);
        c.movt(6, 0x2000); // r6 = 0x20000100
        c.i16(tMovsImm(7, 2));
        c.i32(0xF856u, 0x5027u); // ldr.w r5, [r6, r7, lsl #2] -> r5 = r1
        c.i16(tMovsImm(7, 4));
        c.i32(0xF816u, 0x5007u); // ldrb.w r5, [r6, r7] -> 0xEF
        c.i32(0xF916u, 0x5007u); // ldrsb.w r5, [r6, r7] -> 0xFFFFFFEF
        c.i32(0xF836u, 0x5017u); // ldrh.w r5, [r6, r7, lsl #1] -> 0xBEEF
        c.i32(0xF936u, 0x5017u); // ldrsh.w r5, [r6, r7, lsl #1] -> 0xFFFFBEEF
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(200) >= 200u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x20000108u);
        CHECK_EQ(regValue(cpu, 1), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 2), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 3), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 4), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 5), 0xFFFFBEEFu);
        CHECK_EQ(regValue(cpu, 6), 0x20000100u);
        CHECK_EQ(regValue(cpu, 7), 4u);
        CHECK_EQ(bus.ramWord(0x200000F8u), 0xDEADBEEFu);
        CHECK_EQ(bus.ramWord(0x20000104u), 0xDEADBEEFu);
        CHECK_EQ(bus.ramWord(0x20000108u), 0xDEADBEEFu);
    }
    {
        // 32-bit byte/halfword immediate stores and signed loads (T3).
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0100);
        c.movt(0, 0x2000);
        c.movw(1, 0xBEEF);
        c.i32(0xF880u, 0x1006u); // strb.w r1, [r0, #6]
        c.i32(0xF890u, 0x2006u); // ldrb.w r2, [r0, #6] -> 0xEF
        c.i32(0xF8A0u, 0x1008u); // strh.w r1, [r0, #8]
        c.i32(0xF8B0u, 0x4008u); // ldrh.w r4, [r0, #8] -> 0xBEEF
        c.i32(0xF990u, 0x5006u); // ldrsb.w r5, [r0, #6] -> 0xFFFFFFEF
        c.i32(0xF9B0u, 0x6008u); // ldrsh.w r6, [r0, #8] -> 0xFFFFBEEF
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 2), 0xEFu);
        CHECK_EQ(regValue(cpu, 4), 0xBEEFu);
        CHECK_EQ(regValue(cpu, 5), 0xFFFFFFEFu);
        CHECK_EQ(regValue(cpu, 6), 0xFFFFBEEFu);
        CHECK_EQ(bus.read16(0x20000108u, 0u), 0xBEEFu);
    }
}

void testMovwMovtAndBitfields()
{
    TestScope scope("MOVW/MOVT, bitfields and extend/reverse");
    {
        CodeBuilder c(kCodeBase);
        c.movw(0, 0xABCD);
        c.movt(0, 0x1234); // r0 = 0x1234ABCD
        c.movw(12, 0xEF01);
        c.movt(12, 0x5678); // r12 = 0x5678EF01
        c.movw(1, 0xF834);  // r1 = 0x0000F834
        c.i32(0xF3C1u, 0x1007u); // ubfx r0, r1, #4, #8 -> 0x83
        c.i32(0xF341u, 0x1207u); // sbfx r2, r1, #4, #8 -> 0xFFFFFF83
        c.movw(3, 0xFFFF);
        c.movt(3, 0xFFFF); // r3 = 0xFFFFFFFF
        c.i32(0xF361u, 0x230Bu); // bfi r3, r1, #8, #4 -> 0xFFFFF4FF
        c.movw(4, 0xFFFF);
        c.movt(4, 0xFFFF);
        c.i32(0xF36Fu, 0x140Bu); // bfc r4, #4, #8 -> 0xFFFFF00F
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x83u);
        CHECK_EQ(regValue(cpu, 1), 0xF834u);
        CHECK_EQ(regValue(cpu, 2), 0xFFFFFF83u);
        CHECK_EQ(regValue(cpu, 3), 0xFFFFF4FFu);
        CHECK_EQ(regValue(cpu, 4), 0xFFFFF00Fu);
        CHECK_EQ(regValue(cpu, 12), 0x5678EF01u);
    }
    {
        // 16-bit sign/zero extend and byte reversal (low registers only).
        CodeBuilder c(kCodeBase);
        c.movw(5, 0xF2F4); // r5 = 0x0000F2F4
        c.i16(0xB22Eu);    // sxth r6, r5 -> 0xFFFFF2F4
        c.i16(0xB26Fu);    // sxtb r7, r5 -> 0xFFFFFFF4
        c.i16(0xB2A8u);    // uxth r0, r5 -> 0x0000F2F4
        c.i16(0xB2E9u);    // uxtb r1, r5 -> 0x000000F4
        c.movw(2, 0x1234);
        c.movt(2, 0xABCD); // r2 = 0xABCD1234
        c.i16(0xBA13u);    // rev r3, r2 -> 0x3412CDAB
        c.i16(0xBA54u);    // rev16 r4, r2 -> 0xCDAB3412
        c.i16(0xBAD0u);    // revsh r0, r2 -> 0x00003412
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x00003412u);
        CHECK_EQ(regValue(cpu, 1), 0xF4u);
        CHECK_EQ(regValue(cpu, 2), 0xABCD1234u);
        CHECK_EQ(regValue(cpu, 3), 0x3412CDABu);
        CHECK_EQ(regValue(cpu, 4), 0xCDAB3412u);
        CHECK_EQ(regValue(cpu, 5), 0xF2F4u);
        CHECK_EQ(regValue(cpu, 6), 0xFFFFF2F4u);
        CHECK_EQ(regValue(cpu, 7), 0xFFFFFFF4u);
    }
    {
        // 32-bit REV.W, RBIT, CLZ and extend instructions.
        CodeBuilder c(kCodeBase);
        c.movw(2, 0x1234);
        c.movt(2, 0xABCD); // r2 = 0xABCD1234
        c.i16(tMovsImm(3, 1));
        c.i32(0xFA93u, 0xF4A3u); // rbit r4, r3 -> 0x80000000
        c.movw(5, 0xF2F4);
        c.i32(0xFA4Fu, 0xF685u); // sxtb.w r6, r5 -> 0xFFFFFFF4
        c.i32(0xFA5Fu, 0xF785u); // uxtb.w r7, r5 -> 0x000000F4
        c.i32(0xFA0Fu, 0xF885u); // sxth.w r8, r5 -> 0xFFFFF2F4
        c.i32(0xFA1Fu, 0xF985u); // uxth.w r9, r5 -> 0x0000F2F4
        c.i32(0xFA92u, 0xF082u); // rev.w r0, r2 -> 0x3412CDAB
        c.movw(3, 0x0000);
        c.movt(3, 0x0010); // r3 = 0x00100000
        c.i32(0xFAB3u, 0xFB83u); // clz r11, r3 -> 11
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x3412CDABu);
        CHECK_EQ(regValue(cpu, 2), 0xABCD1234u);
        CHECK_EQ(regValue(cpu, 3), 0x00100000u);
        CHECK_EQ(regValue(cpu, 4), 0x80000000u);
        CHECK_EQ(regValue(cpu, 5), 0xF2F4u);
        CHECK_EQ(regValue(cpu, 6), 0xFFFFFFF4u);
        CHECK_EQ(regValue(cpu, 7), 0xF4u);
        CHECK_EQ(regValue(cpu, 8), 0xFFFFF2F4u);
        CHECK_EQ(regValue(cpu, 9), 0xF2F4u);
        CHECK_EQ(regValue(cpu, 11), 11u);
    }
}

void testLdmStm()
{
    TestScope scope("LDM/STM");
    {
        // 16-bit STMIA/LDMIA with writeback.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0200);
        c.movt(0, 0x2000); // r0 = 0x20000200
        c.movw(7, 0x0200);
        c.movt(7, 0x2000); // r7 = 0x20000200
        c.i16(tMovsImm(1, 1));
        c.i16(tMovsImm(2, 2));
        c.i16(tMovsImm(3, 3));
        c.i16(tStmia(0, 0x0Eu)); // stmia r0!, {r1, r2, r3}
        c.i16(tMovsImm(1, 0));
        c.i16(tMovsImm(2, 0));
        c.i16(tMovsImm(3, 0));
        c.i16(tLdmia(7, 0x70u)); // ldmia r7!, {r4, r5, r6}
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x2000020Cu);
        CHECK_EQ(regValue(cpu, 7), 0x2000020Cu);
        CHECK_EQ(regValue(cpu, 4), 1u);
        CHECK_EQ(regValue(cpu, 5), 2u);
        CHECK_EQ(regValue(cpu, 6), 3u);
        CHECK_EQ(bus.ramWord(0x20000200u), 1u);
        CHECK_EQ(bus.ramWord(0x20000204u), 2u);
        CHECK_EQ(bus.ramWord(0x20000208u), 3u);
    }
    {
        // 32-bit STMIA.W/LDMIA.W with high registers.
        CodeBuilder c(kCodeBase);
        c.movw(8, 0xBBBB);
        c.movt(8, 0xAAAA); // 0xAAAABBBB
        c.movw(9, 0xDDDD);
        c.movt(9, 0xCCCC); // 0xCCCCDDDD
        c.movw(10, 0x5678);
        c.movt(10, 0x1234); // 0x12345678
        c.movw(0, 0x0300);
        c.movt(0, 0x2000);
        c.movw(1, 0x0300);
        c.movt(1, 0x2000);
        c.i32(0xE8A0u, 0x0700u); // stmia.w r0!, {r8, r9, r10}
        c.i32(0xE8B1u, 0x0070u); // ldmia.w r1!, {r4, r5, r6}
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0x2000030Cu);
        CHECK_EQ(regValue(cpu, 1), 0x2000030Cu);
        CHECK_EQ(regValue(cpu, 4), 0xAAAABBBBu);
        CHECK_EQ(regValue(cpu, 5), 0xCCCCDDDDu);
        CHECK_EQ(regValue(cpu, 6), 0x12345678u);
        CHECK_EQ(bus.ramWord(0x20000300u), 0xAAAABBBBu);
        CHECK_EQ(bus.ramWord(0x20000304u), 0xCCCCDDDDu);
        CHECK_EQ(bus.ramWord(0x20000308u), 0x12345678u);
    }
    {
        // PUSH.W {r4, lr} / POP.W {r4, pc} function return.
        const uint32_t funcAddress = kCodeBase + 10u;
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 10)); // +0
        const uint32_t blAddress = c.address(); // +2
        c.blTo(funcAddress);    // +2..+5
        c.i16(tAddsImm8(0, 1)); // +6
        c.selfLoop();           // +8
        c.padTo(funcAddress);   // +10
        c.i32(0xE92Du, 0x4010u); // push.w {r4, lr}
        c.i16(tMovsImm(4, 5));
        c.i16(tAddsReg(0, 0, 4)); // r0 = 15
        c.i32(0xE8BDu, 0x8010u); // pop.w {r4, pc}
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(13), 13u);
        CHECK_EQ(cpu.pc(), kCodeBase + 8u);
        CHECK_EQ(regValue(cpu, 0), 16u);
        CHECK_EQ(regValue(cpu, 4), 0u); // restored
        CHECK_EQ(spValue(cpu), 0x20005000u);
        CHECK_EQ(lrValue(cpu), (blAddress + 4u) | 1u);
    }
}

void testLiteralLoadsAndAddressing()
{
    TestScope scope("literal loads and PC-relative addressing");
    {
        // 16-bit LDR literal and ADR (both align the PC base to 4 bytes).
        CodeBuilder c(kCodeBase);
        c.i16(tLdrLiteral(0, 4)); // +0: base+4+4 = base+8
        c.i16(tAdr(1, 4));        // +2: Align(base+6)+4 = base+8
        c.i16(tNop);              // +4
        c.i16(tNop);              // +6
        c.word(0xDEADBEEFu);      // +8
        c.selfLoop();             // +12
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(3), 3u);
        CHECK_EQ(regValue(cpu, 0), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 1), kCodeBase + 8u);
    }
    {
        // 32-bit LDR.W literal (positive and negative), LDRB.W literal, ADDW PC.
        CodeBuilder c(kCodeBase);
        const uint32_t firstLiteral = kCodeBase + 0x40u;
        const uint32_t afterLiterals = kCodeBase + 0x48u;
        c.i32(0xF8DFu, 0x003Cu); // ldr.w r0, [pc, #0x3C] -> base+4+0x3C
        c.i32(0xF20Fu, 0x0238u); // addw r2, pc, #0x38 -> Align(base+8)+0x38
        c.b32To(afterLiterals);  // +8..+11
        c.padTo(firstLiteral);
        c.word(0xDEADBEEFu);     // +0x40
        c.word(0xCAFEBABEu);     // +0x44
        c.i32(0xF85Fu, 0x1008u); // +0x48: ldr.w r1, [pc, #-8] -> +0x44
        c.i32(0xF81Fu, 0x3010u); // +0x4C: ldrb.w r3, [pc, #-16] -> +0x40 byte 0xEF
        const uint32_t endAddress = c.address(); // +0x50
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(14), 14u);
        CHECK_EQ(cpu.pc(), endAddress);
        CHECK_EQ(regValue(cpu, 0), 0xDEADBEEFu);
        CHECK_EQ(regValue(cpu, 1), 0xCAFEBABEu);
        CHECK_EQ(regValue(cpu, 2), firstLiteral);
        CHECK_EQ(regValue(cpu, 3), 0xEFu);
    }
    {
        // ADDW/SUBW, ADD.W/SUB.W with a modified immediate, ADD.W shifted register.
        CodeBuilder c(kCodeBase);
        c.movw(4, 0x1000);
        c.i32(0xF204u, 0x2534u); // addw r5, r4, #0x234 -> 0x1234
        c.i32(0xF2A4u, 0x2634u); // subw r6, r4, #0x234 -> 0xDCC
        c.i32(0xF504u, 0x5780u); // add.w r7, r4, #0x1000 -> 0x2000
        c.i32(0xF5A4u, 0x5880u); // sub.w r8, r4, #0x1000 -> 0
        c.i32(0xEB04u, 0x0905u); // add.w r9, r4, r5 -> 0x2234
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 4), 0x1000u);
        CHECK_EQ(regValue(cpu, 5), 0x1234u);
        CHECK_EQ(regValue(cpu, 6), 0xDCCu);
        CHECK_EQ(regValue(cpu, 7), 0x2000u);
        CHECK_EQ(regValue(cpu, 8), 0u);
        CHECK_EQ(regValue(cpu, 9), 0x2234u);
    }
}

void testMultiplyDivideAndMisc32()
{
    TestScope scope("multiply, divide and 32-bit ALU");
    {
        // MUL.W, MLA, MLS.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(1, 6));
        c.i16(tMovsImm(2, 7));
        c.i16(tMovsImm(3, 100));
        c.i32(0xFB01u, 0xF002u); // mul.w r0, r1, r2 -> 42
        c.i32(0xFB01u, 0x3002u); // mla r0, r1, r2, r3 -> 142
        c.i32(0xFB01u, 0x3012u); // mls r0, r1, r2, r3 -> 58
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(50) >= 50u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 58u);
    }
    {
        // UMULL, SMULL, UMLAL, SMLAL.
        CodeBuilder c(kCodeBase);
        c.movw(1, 0xFFFF);
        c.movt(1, 0xFFFF); // r1 = 0xFFFFFFFF (-1)
        c.movw(2, 2);
        c.i32(0xFBA1u, 0x3402u); // umull r3, r4, r1, r2 -> 0x1FFFFFFFE
        c.i32(0xFB81u, 0x5602u); // smull r5, r6, r1, r2 -> -2
        c.i16(tMovsImm(7, 5));
        c.i16(tMovsImm(8, 0));
        c.movw(9, 3);
        c.movw(10, 4);
        c.i32(0xFBE9u, 0x780Au); // umlal r7, r8, r9, r10 -> 5 + 12 = 17
        c.i16(tMovsImm(7, 5));
        c.i16(tMovsImm(8, 0));
        c.movw(9, 0xFFFF);
        c.movt(9, 0xFFFF); // -1
        c.movw(10, 3);
        c.i32(0xFBC9u, 0x780Au); // smlal r7, r8, r9, r10 -> 5 + (-3) = 2
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 3), 0xFFFFFFFEu);
        CHECK_EQ(regValue(cpu, 4), 1u);
        CHECK_EQ(regValue(cpu, 5), 0xFFFFFFFEu);
        CHECK_EQ(regValue(cpu, 6), 0xFFFFFFFFu);
        CHECK_EQ(regValue(cpu, 7), 2u);
        CHECK_EQ(regValue(cpu, 8), 0u);
    }
    {
        // SDIV / UDIV including negative dividend and divide-by-zero.
        CodeBuilder c(kCodeBase);
        c.movw(1, 100);
        c.movw(2, 7);
        c.i32(0xFB91u, 0xF0F2u); // sdiv r0, r1, r2 -> 14
        c.i32(0xFBB1u, 0xF3F2u); // udiv r3, r1, r2 -> 14
        c.movw(1, 0xFF9C);
        c.movt(1, 0xFFFF); // r1 = -100
        c.i32(0xFB91u, 0xF4F2u); // sdiv r4, r1, r2 -> -14
        c.i16(tMovsImm(2, 0));
        c.i32(0xFB91u, 0xF5F2u); // sdiv r5, r1, r2 -> 0 (div by zero)
        c.i32(0xFBB1u, 0xF6F2u); // udiv r6, r1, r2 -> 0 (div by zero)
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 14u);
        CHECK_EQ(regValue(cpu, 3), 14u);
        CHECK_EQ(regValue(cpu, 4), 0xFFFFFFF2u);
        CHECK_EQ(regValue(cpu, 5), 0u);
        CHECK_EQ(regValue(cpu, 6), 0u);
    }
    {
        // Modified-immediate ALU: MOV.W/MVN.W/ORN.W, TST/CMP/CMN/TEQ/MOVS.W.
        CodeBuilder c(kCodeBase);
        c.i32(0xF04Fu, 0x4100u); // mov.w r1, #0x80000000
        c.i32(0xF06Fu, 0x02FFu); // mvn.w r2, #0xFF -> 0xFFFFFF00
        c.i32(0xF061u, 0x03FFu); // orn.w r3, r1, #0xFF -> 0xFFFFFF00
        c.i32(0xF011u, 0x4F00u); // tst.w r1, #0x80000000 -> N=1, C=1
        c.i32(0xF1B1u, 0x4F00u); // cmp.w r1, #0x80000000 -> Z=1, C=1
        c.i32(0xF111u, 0x4F00u); // cmn.w r1, #0x80000000 -> Z=1, C=1, V=1
        c.i32(0xEA91u, 0x0F01u); // teq.w r1, r1 -> Z=1, C and V unchanged
        c.i32(0xEA5Fu, 0x0401u); // movs.w r4, r1 -> N=1, C and V unchanged
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(2), 2u); // mov.w r1 is a 32-bit instruction
        CHECK_EQ(cpu.pc(), kCodeBase + 4u);
        CHECK_EQ(regValue(cpu, 1), 0x80000000u);
        CHECK_EQ(cpu.run(100), 100u);
        CHECK_EQ(regValue(cpu, 2), 0xFFFFFF00u);
        CHECK_EQ(regValue(cpu, 3), 0xFFFFFF00u);
        CHECK_EQ(regValue(cpu, 4), 0x80000000u);
        // TST: N=1, C=1; CMP: Z=1, C=1; CMN: Z=1, C=1, V=1; TEQ preserves C/V;
        // MOVS.W keeps C/V from the previous operation.
        CHECK_EQ(nzcv(cpu), kN | kC | kV);
    }
}

void testDualLoadStore()
{
    TestScope scope("LDRD/STRD");
    CodeBuilder c(kCodeBase);
    c.movw(0, 0x0400);
    c.movt(0, 0x2000); // r0 = 0x20000400
    c.movw(1, 0x1234);
    c.movt(1, 0x5678); // r1 = 0x56781234
    c.movw(2, 0xABCD);
    c.movt(2, 0xEF01); // r2 = 0xEF01ABCD
    c.i32(0xE9C0u, 0x1202u); // strd r1, r2, [r0, #8]
    c.i32(0xE9D0u, 0x3402u); // ldrd r3, r4, [r0, #8]
    c.i32(0xE8E0u, 0x1204u); // strd r1, r2, [r0], #16 -> r0 = 0x20000410
    c.i32(0xE950u, 0x5604u); // ldrd r5, r6, [r0, #-16]
    const size_t endMark = c.mark();
    c.selfLoop();
    TestBus bus;
    ArmCpu cpu;
    resetWithCode(cpu, bus, c.words());
    CHECK(cpu.run(200) >= 200u);
    CHECK_EQ(cpu.pc(), c.addressOf(endMark));
    CHECK_EQ(regValue(cpu, 0), 0x20000410u);
    CHECK_EQ(regValue(cpu, 1), 0x56781234u);
    CHECK_EQ(regValue(cpu, 2), 0xEF01ABCDu);
    CHECK_EQ(regValue(cpu, 3), 0x56781234u);
    CHECK_EQ(regValue(cpu, 4), 0xEF01ABCDu);
    CHECK_EQ(regValue(cpu, 5), 0x56781234u);
    CHECK_EQ(regValue(cpu, 6), 0xEF01ABCDu);
    CHECK_EQ(bus.ramWord(0x20000400u), 0x56781234u);
    CHECK_EQ(bus.ramWord(0x20000404u), 0xEF01ABCDu);
    CHECK_EQ(bus.ramWord(0x20000408u), 0x56781234u);
    CHECK_EQ(bus.ramWord(0x2000040Cu), 0xEF01ABCDu);
}

void testSystemInstructions()
{
    TestScope scope("system instructions");
    {
        // CPS, MRS/MSR for PRIMASK and MSP, and APSR write through MSR.
        CodeBuilder c(kCodeBase);
        c.i32(0xF3EFu, 0x8010u); // mrs r0, primask -> 0
        c.i16(0xB672u);          // cpsid i
        c.i32(0xF3EFu, 0x8110u); // mrs r1, primask -> 1
        c.i16(0xB662u);          // cpsie i
        c.i32(0xF3EFu, 0x8210u); // mrs r2, primask -> 0
        c.i16(tMovsImm(3, 1));
        c.i32(0xF383u, 0x8810u); // msr primask, r3 -> 1
        c.i32(0xF3EFu, 0x8410u); // mrs r4, primask -> 1
        c.i32(0xF3EFu, 0x8508u); // mrs r5, msp -> current SP
        c.movw(6, 0x0000);
        c.movt(6, 0xC000);       // r6 = 0xC0000000
        c.i32(0xF386u, 0x8800u); // msr apsr_nzcvq, r6 -> N=1, Z=1
        c.i32(0xF3EFu, 0x8700u); // mrs r7, apsr
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK(cpu.run(100) >= 100u);
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK_EQ(regValue(cpu, 0), 0u);
        CHECK_EQ(regValue(cpu, 1), 1u);
        CHECK_EQ(regValue(cpu, 2), 0u);
        CHECK_EQ(regValue(cpu, 4), 1u);
        CHECK_EQ(regValue(cpu, 5), 0x20005000u);
        CHECK_EQ(regValue(cpu, 7), 0xC0000000u);
        CHECK_EQ(nzcv(cpu), kN | kZ);
    }
    {
        // NOP.W, hints and memory barriers are architecturally no-ops.
        CodeBuilder c(kCodeBase);
        c.i32(0xF3AFu, 0x8000u); // nop.w
        c.i32(0xF3BFu, 0x8F5Fu); // dmb sy
        c.i32(0xF3BFu, 0x8F4Fu); // dsb sy
        c.i32(0xF3BFu, 0x8F6Fu); // isb sy
        c.i16(0xBF10u);          // yield
        c.i16(0xBF40u);          // sev
        const size_t endMark = c.mark();
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(10), 10u); // 2 + 2 + 2 + 2 + 1 + 1
        CHECK_EQ(cpu.pc(), c.addressOf(endMark));
        CHECK(!cpu.faulted());
    }
}

void test32BitAluShifted()
{
    TestScope scope("32-bit ALU shifted register");
    CodeBuilder c(kCodeBase);
    c.i16(tMovsImm(0, 5));
    c.i16(tMovsImm(1, 3));
    c.i16(tSubsReg(2, 0, 1)); // 5 - 3 = 2, C=1
    c.i32(0xEB40u, 0x0301u);  // adc.w r3, r0, r1 -> 5 + 3 + 1 = 9, C=0
    c.i32(0xEB60u, 0x0401u);  // sbc.w r4, r0, r1 -> 5 - 3 - 1 = 1, C=1
    c.i32(0xEBC0u, 0x0501u);  // rsb.w r5, r0, r1 -> 3 - 5 = -2, C=0, N=1
    c.movw(6, 0xFF00);
    c.i16(tMovsImm(7, 0x0F));
    c.i32(0xEA06u, 0x2307u);  // and.w r3, r6, r7, lsl #8 -> 0xF00
    c.i32(0xEA26u, 0x2407u);  // bic.w r4, r6, r7, lsl #8 -> 0xF000
    c.i32(0xEA47u, 0x1516u);  // orr.w r5, r7, r6, lsr #4 -> 0xFFF
    const size_t beforeEor = c.mark();
    c.i32(0xEA96u, 0x2037u);  // eors.w r0, r6, r7, ror #8 -> 0x0F00FF00, C=0
    const size_t endMark = c.mark();
    c.selfLoop();
    TestBus bus;
    ArmCpu cpu;
    resetWithCode(cpu, bus, c.words());
    // 1 + 1 + 1 + 2 + 2 + 2 + 2 + 1 + 2 + 2 + 2 = 18 cycles to the EORS.
    CHECK_EQ(cpu.run(18), 18u);
    CHECK_EQ(cpu.pc(), c.addressOf(beforeEor));
    CHECK_EQ(regValue(cpu, 3), 0x00000F00u);
    CHECK_EQ(regValue(cpu, 4), 0x0000F000u);
    CHECK_EQ(regValue(cpu, 5), 0x00000FFFu);
    CHECK_EQ(regValue(cpu, 6), 0x0000FF00u);
    CHECK_EQ(regValue(cpu, 7), 0x0Fu);
    // The 32-bit ALU instructions above have S=0, so C=1 from the initial SUBS
    // is still alive.
    CHECK_EQ(nzcv(cpu), kC);
    CHECK_EQ(cpu.run(2), 2u);
    CHECK_EQ(cpu.pc(), c.addressOf(endMark));
    CHECK_EQ(regValue(cpu, 0), 0x0F00FF00u);
    // EORS.W sets N and Z and takes C from the ROR shifter: ROR #8 of 0x0F
    // rotates bit 7 (0) into the carry, V stays 0.
    CHECK_EQ(nzcv(cpu), 0u);
}

void testFaults()
{
    TestScope scope("faults");
    {
        // UDF: fault on the second instruction, cycles executed so far reported.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { tMovsImm(0, 1), 0xDE00u, tNop });
        CHECK_EQ(cpu.run(100), 1u);
        CHECK(cpu.faulted());
        CHECK(!cpu.halted());
        CHECK_EQ(cpu.cycles(), 1u);
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "UDF");
        CHECK_EQ(cpu.run(100), 0u);
    }
    {
        // Unknown 16-bit encoding.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xB700u, tNop });
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "undefined Thumb instruction");
        CHECK_EQ(cpu.pc(), kCodeBase);
    }
    {
        // SVC and BKPT are not modeled and fault cleanly.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xDF05u, tNop });
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "SVC #0x0005");
    }
    {
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xBE00u, tNop });
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "BKPT");
    }
    {
        // BX to an unmapped address: branch succeeds, next fetch faults.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0001);
        c.movt(0, 0x3000); // r0 = 0x30000001
        c.i16(tBx(0));
        c.i16(tNop);
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(100), 6u); // movw 2 + movt 2 + bx 2
        CHECK(cpu.faulted());
        CHECK_EQ(cpu.pc(), 0x30000000u);
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "instruction fetch from unmapped address 0x30000000");
    }
    {
        // BX to an even address (non-Thumb) faults.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { tMovsImm(0, 0x40), tBx(0), tNop });
        CHECK_EQ(cpu.run(100), 1u);
        CHECK(cpu.faulted());
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "non-Thumb");
    }
    {
        // Unaligned stack pointer on PUSH.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x7002);
        c.movt(0, 0x2000); // r0 = 0x20007002
        c.i16(tMovHigh(13, 0)); // mov sp, r0
        c.i16(tPush(0x01u, false)); // push {r0}
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(100), 5u); // movw 2 + movt 2 + mov sp 1
        CHECK(cpu.faulted());
        CHECK_EQ(cpu.pc(), kCodeBase + 10u);
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "unaligned stack pointer");
    }
    {
        // Unaligned STMIA base.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0002);
        c.movt(0, 0x2000);
        c.i16(tStmia(0, 0x02u));
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(100), 4u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "unaligned LDM/STM");
    }
    {
        // Empty register list is an undefined encoding.
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x0100);
        c.movt(0, 0x2000);
        c.i16(tLdmia(0, 0u));
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(100), 4u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "undefined Thumb instruction 0xc800");
    }
    {
        // Unsupported coprocessor encoding and unsupported exclusive access.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xEC00u, 0x0000u });
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "Thumb-2");
    }
    {
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xE850u, 0x0F00u }); // ldrex r0, [r0]
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "exclusive or table-branch");
    }
    {
        // BFI with msb < lsb.
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, { 0xF360u, 0x1302u, tNop }); // bfi r3, r0, #4, #2
        CHECK_EQ(cpu.run(100), 0u);
        CHECK(cpu.faulted());
        CHECK_CONTAINS(cpu.faultMessage().toStdString(), "msb < lsb");
    }
}

void testCycleAccounting()
{
    TestScope scope("cycle accounting");
    {
        // 1 cycle per simple instruction, 2 for a taken 16-bit branch, and a
        // single instruction may overshoot the budget.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tMovsImm(1, 2));
        c.i16(tAddsReg(0, 0, 1));
        c.i16(tNop);
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(0), 0u);
        CHECK_EQ(cpu.cycles(), 0u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_EQ(regValue(cpu, 0), 1u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.cycles(), 3u);
        CHECK_EQ(cpu.pc(), kCodeBase + 6u);
        CHECK_EQ(regValue(cpu, 0), 3u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.cycles(), 4u);
        CHECK_EQ(cpu.pc(), kCodeBase + 8u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.cycles(), 6u);
        CHECK_EQ(cpu.pc(), kCodeBase + 8u);
        const uint64_t extra = cpu.run(3);
        CHECK(extra >= 3u);
        CHECK_EQ(cpu.cycles(), 6u + extra);
    }
    {
        // 32-bit instruction = 2 cycles, load/store = +1 cycle (16-bit = 2,
        // 32-bit = 3).
        CodeBuilder c(kCodeBase);
        c.movw(0, 0x1234);       // +0: 2 cycles
        c.i16(tLdrImm(1, 0, 0)); // +4: 2 cycles
        c.i32(0xF8D0u, 0x2000u); // +6: ldr.w r2, [r0] -> 3 cycles
        c.i16(tStrImm(1, 0, 0)); // +10: 2 cycles
        c.selfLoop();            // +12: 2 cycles
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 4u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 6u);
        CHECK_EQ(cpu.run(3), 3u);
        CHECK_EQ(cpu.pc(), kCodeBase + 10u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
    }
    {
        // Taken conditional branch costs 2, not-taken costs 1.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 0)); // +0: Z=1
        c.bccTo(kCodeBase + 8u, kCondEq); // +2: taken -> +8 (2 cycles)
        c.i16(tMovsImm(1, 0xEE)); // +4: skipped
        c.i16(tMovsImm(2, 0x33)); // +6: skipped
        c.bccTo(kCodeBase + 12u, kCondNe); // +8: not taken (1 cycle)
        c.i16(tMovsImm(3, 0x44)); // +10
        c.selfLoop();             // +12
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 8u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.pc(), kCodeBase + 10u);
        CHECK_EQ(cpu.run(1), 1u);
        CHECK_EQ(cpu.pc(), kCodeBase + 12u);
        CHECK_EQ(regValue(cpu, 1), 0u);
        CHECK_EQ(regValue(cpu, 2), 0u);
        CHECK_EQ(regValue(cpu, 3), 0x44u);
    }
    {
        // PUSH/POP cost 2 cycles each.
        CodeBuilder c(kCodeBase);
        c.i16(tPush(0x01u, false));
        c.i16(tPop(0x01u, false));
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_EQ(cpu.run(2), 2u);
        CHECK_EQ(cpu.pc(), kCodeBase + 4u);
        CHECK_EQ(cpu.cycles(), 4u);
    }
    {
        // A skipped 32-bit instruction inside an IT block still costs 2 cycles.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));   // Z=0
        c.i16(tIt(kCondEq, 0x8u));
        c.movw(1, 0x1234);       // skipped: 2 cycles
        const size_t nopMark = c.mark();
        c.i16(tNop);
        c.selfLoop();
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(4), 4u);
        CHECK_EQ(cpu.pc(), c.addressOf(nopMark));
        CHECK_EQ(regValue(cpu, 1), 0u);
    }
    {
        // WFI halts and consumes the rest of the budget; reset resumes it.
        CodeBuilder c(kCodeBase);
        c.i16(tMovsImm(0, 1));
        c.i16(tWfi);
        c.i16(tNop);
        TestBus bus;
        ArmCpu cpu;
        resetWithCode(cpu, bus, c.words());
        CHECK_EQ(cpu.run(1), 1u);
        CHECK(!cpu.halted());
        CHECK_EQ(cpu.pc(), kCodeBase + 2u);
        CHECK_EQ(cpu.run(100), 100u);
        CHECK(cpu.halted());
        CHECK(!cpu.faulted());
        CHECK_EQ(cpu.cycles(), 101u);
        CHECK_EQ(cpu.pc(), kCodeBase + 4u);
        CHECK_EQ(cpu.run(100), 0u);
        cpu.reset(bus);
        CHECK(!cpu.halted());
        CHECK_EQ(cpu.cycles(), 0u);
        CHECK_EQ(cpu.pc(), kCodeBase);
    }
}

void testCompiledProgram()
{
    TestScope scope("compiled C program");
    // Compiled from a small C program with:
    //   arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -ffreestanding -nostdlib
    // The program computes sum_to(10) = 55 and sum_to(20) * 3 = 630 using a
    // runtime loop (INPUT is volatile), stores them at 0x20000000/0x20000004
    // and ends in an infinite loop. The image starts with the vector table.
    static const uint8_t kImage[] = {
        0x00, 0x10, 0x00, 0x20, 0x09, 0x00, 0x00, 0x08, 0x4f, 0xf0, 0x00, 0x53,
        0x0a, 0x22, 0x9a, 0x60, 0x99, 0x68, 0x00, 0x22, 0x01, 0x23, 0x99, 0x42,
        0x0f, 0xd2, 0x4f, 0xf0, 0x00, 0x53, 0x1a, 0x60, 0x14, 0x22, 0x9a, 0x60,
        0x99, 0x68, 0x01, 0x22, 0x00, 0x23, 0x91, 0x42, 0x08, 0xd2, 0x4f, 0xf0,
        0x00, 0x52, 0x03, 0xeb, 0x43, 0x03, 0x53, 0x60, 0xfe, 0xe7, 0x1a, 0x44,
        0x01, 0x33, 0xea, 0xe7, 0x13, 0x44, 0x01, 0x32, 0xf1, 0xe7
    };
    TestBus bus;
    for (size_t index = 0; index < sizeof(kImage); ++index) {
        bus.writeFlashByte(kBootBase + static_cast<uint32_t>(index), kImage[index]);
    }
    ArmCpu cpu;
    cpu.reset(bus);
    CHECK(!cpu.faulted());
    CHECK_EQ(spValue(cpu), 0x20001000u);
    CHECK_EQ(cpu.pc(), 0x08000008u);

    const uint64_t first = cpu.run(1000);
    CHECK(first > 100u);
    CHECK(!cpu.faulted());
    CHECK(!cpu.halted());
    CHECK_EQ(bus.ramWord(0x20000000u), 55u);
    CHECK_EQ(bus.ramWord(0x20000004u), 630u);
    CHECK_EQ(bus.ramWord(0x20000008u), 20u);
    const uint32_t stopPc = cpu.pc();
    CHECK_EQ(stopPc, 0x08000038u); // `b .` at the end of the program
    CHECK_EQ(cpu.run(50), 50u);
    CHECK_EQ(cpu.pc(), stopPc);
    CHECK_EQ(bus.ramWord(0x20000000u), 55u);
    CHECK_EQ(bus.ramWord(0x20000004u), 630u);
    std::printf("compiled C program: ran %llu cycles, outputs verified, stopped at self-loop\n",
        static_cast<unsigned long long>(first));
}

// ---------------------------------------------------------------------------
// Demo firmware validation
// ---------------------------------------------------------------------------

std::filesystem::path findRepoRoot()
{
    std::vector<std::filesystem::path> candidates;
    const std::filesystem::path sourceFile(__FILE__);
    candidates.push_back(sourceFile.parent_path().parent_path());
    std::error_code error;
    const std::filesystem::path cwd = std::filesystem::current_path(error);
    if (!error) {
        candidates.push_back(cwd);
        candidates.push_back(cwd.parent_path());
        candidates.push_back(cwd.parent_path().parent_path());
    }
    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(candidate / "firmware" / "demos" / "stm32-blinky" / "firmware.hex")) {
            return candidate;
        }
    }
    return {};
}

struct Transition {
    uint64_t ms;
    bool state;
};

struct DemoResult {
    bool ran = false;
    std::string uart;
    std::vector<Transition> ledTransitions;
    std::vector<Transition> buzzerTransitions;
    std::vector<Transition> statusLedTransitions;
    uint64_t cycles = 0u;
    uint64_t totalMs = 0u;
    bool faulted = false;
    std::string faultMessage;
    bool halted = false;
    uint32_t unmappedReads = 0u;
    uint32_t unmappedWrites = 0u;
    uint32_t flashWrites = 0u;
    uint32_t imageOutOfRange = 0u;
    bool ledAt3000 = false;
    uint32_t pc = 0u;
};

// Timeline used for both demos:
//   0..400 ms     button up, pot mid-scale (adc 2048)
//   400..1500 ms  button held down
//   1500..3400 ms button up; pot moves to 3800 at 2200 ms
//   2500 ms       one character is injected on the UART receive line
DemoResult runDemoFirmware(DemoBus::Target target, const std::filesystem::path& hexPath)
{
    DemoResult result;
    DemoBus bus(target);
    if (!bus.loadHex(hexPath.string())) {
        reportFailure(__FILE__, __LINE__, "failed to load Intel HEX: " + hexPath.string());
        return result;
    }
    if (bus.imageOutOfRange != 0u) {
        reportFailure(__FILE__, __LINE__, "firmware image contains data outside flash/RAM");
        return result;
    }

    ArmCpu cpu;
    cpu.reset(bus);
    CHECK(!cpu.faulted());
    CHECK(!cpu.halted());
    CHECK_STR(cpu.architecture().toStdString(), "arm");
    CHECK(!cpu.coreName().isEmpty());
    const QVariantMap state = cpu.debugState();
    for (int index = 0; index < 13; ++index) {
        CHECK(state.contains(QStringLiteral("r%1").arg(index)));
    }
    CHECK(state.contains(QStringLiteral("sp")));
    CHECK(state.contains(QStringLiteral("lr")));
    CHECK(state.contains(QStringLiteral("pc")));
    CHECK(state.contains(QStringLiteral("xpsr")));
    CHECK(state.contains(QStringLiteral("cycles")));

    const uint32_t clockHz = (target == DemoBus::Target::Stm32) ? 72000000u : 133000000u;
    const uint64_t cyclesPerMs = clockHz / 1000u;
    const uint64_t totalMs = 3400u;
    const uint32_t bootBase = bus.bootAddress();

    bool initializedLed = false;
    bool lastLed = false;
    bool lastBuzzer = false;
    bool lastStatusLed = false;
    bool injected = false;
    bool sawLedAt3000 = false;
    uint64_t iterations = 0u;

    while (true) {
        const uint64_t simMs = cpu.cycles() / cyclesPerMs;
        if (simMs >= totalMs || cpu.faulted() || cpu.halted() || ++iterations > totalMs * 3u) {
            break;
        }
        bus.buttonPressed = simMs >= 400u && simMs < 1500u;
        bus.potAdc = simMs >= 2200u ? 3800u : 2048u;
        if (!injected && simMs >= 2500u) {
            bus.injectUartByte('X');
            injected = true;
        }
        cpu.run(cyclesPerMs);
        if (cpu.faulted() || cpu.halted()) {
            break;
        }
        const uint64_t afterMs = cpu.cycles() / cyclesPerMs;
        const bool led = bus.ledOn();
        const bool buzzer = bus.buzzerOn();
        const bool statusLed = bus.statusLedOn();
        if (!initializedLed) {
            initializedLed = true;
            lastLed = led;
            lastBuzzer = buzzer;
            lastStatusLed = statusLed;
        } else {
            if (led != lastLed) {
                result.ledTransitions.push_back({ afterMs, led });
                lastLed = led;
            }
            if (buzzer != lastBuzzer) {
                result.buzzerTransitions.push_back({ afterMs, buzzer });
                lastBuzzer = buzzer;
            }
            if (statusLed != lastStatusLed) {
                result.statusLedTransitions.push_back({ afterMs, statusLed });
                lastStatusLed = statusLed;
            }
        }
        if (afterMs == 3000u || (afterMs >= 3000u && !sawLedAt3000)) {
            sawLedAt3000 = true;
            result.ledAt3000 = led;
        }
    }

    result.ran = true;
    result.uart = bus.uartTx;
    result.cycles = cpu.cycles();
    result.totalMs = cpu.cycles() / cyclesPerMs;
    result.faulted = cpu.faulted();
    result.faultMessage = cpu.faultMessage().toStdString();
    result.halted = cpu.halted();
    result.unmappedReads = static_cast<uint32_t>(bus.unmappedReads.size());
    result.unmappedWrites = static_cast<uint32_t>(bus.unmappedWrites.size());
    result.flashWrites = bus.flashWrites;
    result.imageOutOfRange = bus.imageOutOfRange;
    result.ledAt3000 = sawLedAt3000 ? result.ledAt3000 : lastLed;
    result.pc = cpu.pc();

    // Common behaviour checks shared by both targets.
    CHECK(!result.faulted);
    if (result.faulted) {
        std::fprintf(stderr, "  fault: %s (pc=0x%08x)\n", result.faultMessage.c_str(), result.pc);
    }
    CHECK(!result.halted);
    CHECK(result.totalMs >= totalMs);
    CHECK_EQ(result.unmappedReads, 0u);
    CHECK_EQ(result.unmappedWrites, 0u);
    CHECK_EQ(result.flashWrites, 0u);
    CHECK(result.pc >= bootBase && result.pc < bootBase + 0x10000u);

    // UART output: banner, prompt, button announcements, echo and status lines.
    const std::string& uart = result.uart;
    CHECK_CONTAINS(uart, "ready @ ");
    CHECK_CONTAINS(uart, "> ");
    CHECK_CONTAINS(uart, "[BTN] pressed: LED held ON, buzzer ON\r\n");
    CHECK_CONTAINS(uart, "[BTN] released: resume blink, buzzer OFF\r\n");
    CHECK_CONTAINS(uart, "X");

    std::vector<std::string> statusLines;
    {
        size_t start = 0u;
        while (start < uart.size()) {
            size_t end = uart.find("\r\n", start);
            if (end == std::string::npos) {
                break;
            }
            const std::string line = uart.substr(start, end - start);
            const size_t marker = line.find("status:");
            if (marker != std::string::npos) {
                // A character echoed immediately before the report shares its line.
                statusLines.push_back(line.substr(marker));
            }
            start = end + 2u;
        }
    }
    CHECK(statusLines.size() >= 3u);

    // LED: blinks with a 660 ms period at mid-scale, then is forced on while
    // the button is held, then resumes blinking.
    bool sawOffBeforePress = false;
    bool sawOnAtPress = false;
    bool sawOnAfterRelease = false;
    bool sawOffAfterRelease = false;
    for (const Transition& transition : result.ledTransitions) {
        if (!transition.state && transition.ms >= 300u && transition.ms <= 380u) {
            sawOffBeforePress = true;
        }
        if (transition.state && transition.ms >= 395u && transition.ms <= 430u) {
            sawOnAtPress = true;
        }
        if (transition.ms > 430u && transition.ms < 1490u) {
            reportFailure(__FILE__, __LINE__, "LED changed while the button was held");
        }
        if (transition.ms > 1500u && transition.ms < 3400u) {
            if (transition.state) {
                sawOnAfterRelease = true;
            } else {
                sawOffAfterRelease = true;
            }
        }
    }
    CHECK(sawOffBeforePress);
    CHECK(sawOnAtPress);
    CHECK(sawOnAfterRelease);
    CHECK(sawOffAfterRelease);

    // Buzzer: on while pressed, off otherwise.
    CHECK_EQ(result.buzzerTransitions.size(), 2u);
    if (result.buzzerTransitions.size() == 2u) {
        CHECK(result.buzzerTransitions[0].state);
        CHECK(result.buzzerTransitions[0].ms >= 395u && result.buzzerTransitions[0].ms <= 430u);
        CHECK(!result.buzzerTransitions[1].state);
        CHECK(result.buzzerTransitions[1].ms >= 1495u && result.buzzerTransitions[1].ms <= 1535u);
    }

    // First status line: button held down, LED forced on, mid-scale pot.
    if (statusLines.size() >= 1u) {
        CHECK_CONTAINS(statusLines[0], "btn=DOWN");
        CHECK_CONTAINS(statusLines[0], "led=ON ");
        CHECK_CONTAINS(statusLines[0], "adc=2048");
        CHECK_CONTAINS(statusLines[0], "pot=1.65V");
        CHECK_CONTAINS(statusLines[0], "blink=660ms");
    }
    // Second status line: released, mid-scale pot, LED off at that instant.
    if (statusLines.size() >= 2u) {
        CHECK_CONTAINS(statusLines[1], "btn=up  ");
        CHECK_CONTAINS(statusLines[1], "led=OFF");
        CHECK_CONTAINS(statusLines[1], "adc=2048");
        CHECK_CONTAINS(statusLines[1], "blink=660ms");
    }
    // Third status line: pot moved to 3800, blink period scaled to 1121 ms.
    if (statusLines.size() >= 3u) {
        CHECK_CONTAINS(statusLines[2], "btn=up  ");
        CHECK_CONTAINS(statusLines[2], "adc=3800");
        CHECK_CONTAINS(statusLines[2], "pot=3.06V");
        CHECK_CONTAINS(statusLines[2], "blink=1121ms");
    }

    // Register-level configuration checks.
    if (target == DemoBus::Target::Stm32) {
        CHECK_EQ((bus.gpioA.crl >> 20) & 0xFu, 0x3u); // PA5 output push-pull
        CHECK_EQ(bus.gpioA.crl & 0xFu, 0x8u);         // PA0 input pull-up/down
        CHECK_EQ((bus.gpioA.odr >> 0) & 1u, 1u);      // PA0 pull-up selected
        CHECK_EQ((bus.gpioA.crl >> 4) & 0xFu, 0x0u);  // PA1 analog
        CHECK_EQ((bus.gpioB.crh >> 0) & 0xFu, 0x3u);  // PB8 output push-pull
        CHECK_EQ((bus.gpioC.crh >> 20) & 0xFu, 0x3u); // PC13 output push-pull
        CHECK_EQ(bus.usart1Cr1 & ((1u << 13) | (1u << 3)), (1u << 13) | (1u << 3));
        CHECK_EQ(bus.adc1Sqr3 & 0x1Fu, 1u);
        CHECK_EQ(bus.adc1Cr2 & ((1u << 0) | (1u << 22)), (1u << 0) | (1u << 22));
        CHECK_CONTAINS(uart, "STM32F103 ready @ 72 MHz");
        CHECK_CONTAINS(uart, "PA5 LED | PA0 button | PB8 buzzer | PA1 pot (ADC1 ch1)");
        CHECK(result.ledAt3000 == false);
        // PC13 (onboard LED, active low) toggles once per status report.
        CHECK_EQ(result.statusLedTransitions.size(), 3u);
        if (result.statusLedTransitions.size() == 3u) {
            CHECK(result.statusLedTransitions[0].state);
            CHECK(result.statusLedTransitions[0].ms >= 995u && result.statusLedTransitions[0].ms <= 1010u);
            CHECK(!result.statusLedTransitions[1].state);
            CHECK(result.statusLedTransitions[1].ms >= 1995u && result.statusLedTransitions[1].ms <= 2010u);
            CHECK(result.statusLedTransitions[2].state);
            CHECK(result.statusLedTransitions[2].ms >= 2995u && result.statusLedTransitions[2].ms <= 3010u);
        }
    } else {
        CHECK_EQ(bus.ioBank0Ctrl[13], 5u);
        CHECK_EQ(bus.ioBank0Ctrl[14], 5u);
        CHECK_EQ(bus.ioBank0Ctrl[15], 5u);
        CHECK_EQ(bus.padsBank0[14], (1u << 3) | (1u << 6)); // PUE | IE
        CHECK_EQ(bus.padsBank0[13] & ((1u << 3) | (1u << 2) | (1u << 7)), 0u);
        CHECK_EQ(bus.padsBank0[15] & ((1u << 3) | (1u << 2) | (1u << 7)), 0u);
        CHECK_EQ(bus.sioOe & ((1u << 13) | (1u << 15)), (1u << 13) | (1u << 15));
        CHECK_EQ(bus.uart0Cr, 0x301u);
        CHECK_EQ(bus.uart0Ibrd, 72u);
        CHECK_EQ(bus.uart0Fbrd, 10u);
        CHECK_CONTAINS(uart, "RP2040 Pico ready @ 133 MHz");
        CHECK_CONTAINS(uart, "GP15 LED | GP14 button | GP13 buzzer | GP26 pot (ADC0)");
        CHECK(result.ledAt3000 == false);
        CHECK(result.statusLedTransitions.empty());
    }
    return result;
}

void testDemoFirmware()
{
    TestScope scope("demo firmware");
    const std::filesystem::path root = findRepoRoot();
    if (root.empty()) {
        std::printf("SKIP demo firmware validation: firmware.hex not found\n");
        return;
    }
    const auto stmPath = root / "firmware" / "demos" / "stm32-blinky" / "firmware.hex";
    const auto picoPath = root / "firmware" / "demos" / "pico-blinky" / "firmware.hex";

    {
        TestScope inner("stm32-blinky firmware");
        const DemoResult result = runDemoFirmware(DemoBus::Target::Stm32, stmPath);
        std::printf("stm32-blinky: %llu ms, %llu cycles, %zu UART bytes, %zu LED transitions, fault=%d\n",
            static_cast<unsigned long long>(result.totalMs), static_cast<unsigned long long>(result.cycles),
            result.uart.size(), result.ledTransitions.size(), result.faulted ? 1 : 0);
    }
    {
        TestScope inner("pico-blinky firmware");
        const DemoResult result = runDemoFirmware(DemoBus::Target::Pico, picoPath);
        std::printf("pico-blinky:  %llu ms, %llu cycles, %zu UART bytes, %zu LED transitions, fault=%d\n",
            static_cast<unsigned long long>(result.totalMs), static_cast<unsigned long long>(result.cycles),
            result.uart.size(), result.ledTransitions.size(), result.faulted ? 1 : 0);
    }
}

} // namespace

int main()
{
    testResetVector();
    testArithmeticAndFlags();
    testBranchesAndCalls();
    testItBlocks();
    testStackAndMemory();
    testLoadStoreWidths();
    testMovwMovtAndBitfields();
    testLdmStm();
    testLiteralLoadsAndAddressing();
    testMultiplyDivideAndMisc32();
    testDualLoadStore();
    testSystemInstructions();
    test32BitAluShifted();
    testFaults();
    testCycleAccounting();
    testCompiledProgram();
    testDemoFirmware();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
