// SPDX-License-Identifier: MIT
//
// End-to-end validation harness for firmware/demos/uno-counter/firmware.hex.
//
// Loads the tracked Intel HEX image, runs it on the AvrCpu core through a mock
// bus that implements the ATmega328P peripherals used by the demo (GPIO, USART0
// and ADC0), and checks the observable behavior over several simulated seconds:
//
//   * boot banner and periodic status lines over USART0;
//   * LED blinking on D9 (PB1) and D13 (PB5) with periods mapped from ADC0;
//   * 10-bit ADC scaling to voltage and to the 120..1200 ms blink period;
//   * debounced button on D2 (PD2): holds LEDs and buzzer on, prints press and
//     release messages with an incrementing counter, and resumes blinking;
//   * USART0 RX echo;
//   * no faults and no accesses outside the ATmega328P data space.
//
// Build and run with validate.sh, or compile manually together with
// src/sim/cpu_avr.cpp and Qt6::Core.

#include "sim/bus.h"
#include "sim/cpu_avr.h"

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <string>
#include <vector>

using namespace swmcu::sim;

namespace {

constexpr uint64_t kCyclesPerMs = 16000; // ATmega328P runs at 16 MHz
constexpr uint64_t kCyclesPerSecond = 1000 * kCyclesPerMs;

uint64_t msToCycles(double milliseconds)
{
    return static_cast<uint64_t>(milliseconds * static_cast<double>(kCyclesPerMs) + 0.5);
}

std::string formatMs(uint64_t cycles)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.2f ms", static_cast<double>(cycles) / double(kCyclesPerMs));
    return buffer;
}

// ---------------------------------------------------------------------------
// Intel HEX loading and CRC-32
// ---------------------------------------------------------------------------

int hexNibble(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

bool parseIntelHex(const std::string& path, std::vector<uint8_t>& image, std::string& error)
{
    std::ifstream in(path);
    if (!in) {
        error = "cannot open " + path;
        return false;
    }
    uint32_t upper = 0;
    bool sawEof = false;
    bool sawData = false;
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.erase(line.begin());
        if (line.empty())
            continue;
        if (line[0] != ':') {
            error = "line " + std::to_string(lineNo) + ": missing ':'";
            return false;
        }
        if (line.size() < 11 || ((line.size() - 1) % 2) != 0) {
            error = "line " + std::to_string(lineNo) + ": malformed record";
            return false;
        }
        std::vector<uint8_t> raw;
        for (size_t i = 1; i < line.size(); i += 2) {
            const int hi = hexNibble(line[i]);
            const int lo = hexNibble(line[i + 1]);
            if (hi < 0 || lo < 0) {
                error = "line " + std::to_string(lineNo) + ": non-hex digit";
                return false;
            }
            raw.push_back(static_cast<uint8_t>((hi << 4) | lo));
        }
        const uint8_t len = raw[0];
        if (raw.size() != static_cast<size_t>(len) + 5) {
            error = "line " + std::to_string(lineNo) + ": bad record length";
            return false;
        }
        uint8_t sum = 0;
        for (uint8_t b : raw)
            sum = static_cast<uint8_t>(sum + b);
        if (sum != 0) {
            error = "line " + std::to_string(lineNo) + ": checksum mismatch";
            return false;
        }
        const uint16_t addr16 = static_cast<uint16_t>((static_cast<uint16_t>(raw[1]) << 8) | raw[2]);
        const uint8_t type = raw[3];
        const uint8_t* payload = raw.data() + 4;
        if (type == 0x00) {
            for (uint32_t i = 0; i < len; ++i) {
                const uint32_t absolute = upper + addr16 + i;
                if (absolute >= 32u * 1024u) {
                    error = "line " + std::to_string(lineNo) + ": data beyond 32 KiB flash";
                    return false;
                }
                if (image.size() <= absolute)
                    image.resize(absolute + 1, 0xFF);
                image[absolute] = payload[i];
                sawData = true;
            }
        } else if (type == 0x01) {
            sawEof = true;
            break;
        } else if (type == 0x02) {
            if (len != 2) {
                error = "line " + std::to_string(lineNo) + ": bad extended segment record";
                return false;
            }
            upper = static_cast<uint32_t>((payload[0] << 8) | payload[1]) << 4;
        } else if (type == 0x04) {
            if (len != 2) {
                error = "line " + std::to_string(lineNo) + ": bad extended linear record";
                return false;
            }
            upper = static_cast<uint32_t>((payload[0] << 8) | payload[1]) << 16;
        } else {
            error = "line " + std::to_string(lineNo) + ": unsupported record type " + std::to_string(type);
            return false;
        }
    }
    if (!sawEof) {
        error = "missing end-of-file record";
        return false;
    }
    if (!sawData || image.empty()) {
        error = "no data records";
        return false;
    }
    return true;
}

uint32_t crc32(const std::vector<uint8_t>& data)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}

std::string toHex32(uint32_t value)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

// ---------------------------------------------------------------------------
// Mock Arduino Uno bus: GPIO, USART0, ADC0 and 2 KiB SRAM.
// ---------------------------------------------------------------------------

struct Edge {
    uint64_t cycle;
    bool on;
};

struct TxByte {
    uint64_t cycle;
    uint8_t value;
};

class UnoBus final : public Bus {
public:
    static constexpr uint32_t kFlashSize = 32u * 1024u;
    static constexpr uint64_t kAdcConversionCycles = 208; // 13 ADC clocks x prescaler 16

    std::array<uint8_t, kFlashSize> flash{};
    std::array<uint8_t, 0x900> sram{}; // data addresses 0x0000..0x08FF

    // GPIO
    uint8_t ddr[4] = {0, 0, 0, 0};
    uint8_t port[4] = {0, 0, 0, 0};
    bool buttonPressed = false;
    bool ledD9On = false;
    bool ledD13On = false;
    bool buzzerOn = false;
    std::vector<Edge> ledD9Edges;
    std::vector<Edge> ledD13Edges;
    std::vector<Edge> buzzerEdges;

    // USART0
    std::deque<uint8_t> rxQueue;
    std::vector<TxByte> tx;

    // ADC0
    uint8_t admux = 0;
    uint8_t adcsra = 0;
    uint16_t adcData = 0;
    double adcVolts = 0.0;
    bool adcBusy = false;
    uint64_t adcDoneCycle = 0;

    // Diagnostics
    uint64_t unmappedReads = 0;
    uint64_t unmappedWrites = 0;
    uint64_t portbWrites = 0;
    uint64_t csraWrites = 0;

    UnoBus()
    {
        flash.fill(0xFF);
        sram.fill(0);
    }

    void loadImage(const std::vector<uint8_t>& image)
    {
        flash.fill(0xFF);
        std::copy(image.begin(), image.end(), flash.begin());
    }

    void setAdcCode(int code)
    {
        code = std::clamp(code, 0, 1023);
        adcVolts = 3.3 * static_cast<double>(code) / 1023.0;
    }

    void setButton(bool pressed) { buttonPressed = pressed; }

    void injectRx(const std::string& bytes)
    {
        for (char c : bytes)
            rxQueue.push_back(static_cast<uint8_t>(c));
    }

    std::string txString() const
    {
        std::string out;
        out.reserve(tx.size());
        for (const TxByte& b : tx)
            out.push_back(static_cast<char>(b.value));
        return out;
    }

    std::string txStringFrom(size_t index) const
    {
        std::string out;
        for (size_t i = index; i < tx.size(); ++i)
            out.push_back(static_cast<char>(tx[i].value));
        return out;
    }

    size_t findTx(size_t fromIndex, const std::string& needle) const
    {
        if (needle.empty())
            return fromIndex;
        for (size_t i = fromIndex; i + needle.size() <= tx.size(); ++i) {
            bool match = true;
            for (size_t j = 0; j < needle.size(); ++j) {
                if (tx[i + j].value != static_cast<uint8_t>(needle[j])) {
                    match = false;
                    break;
                }
            }
            if (match)
                return i;
        }
        return std::string::npos;
    }

    // Bus interface ---------------------------------------------------------

    uint32_t bootAddress() const override { return 0; }

    uint8_t read8(uint32_t addr, uint64_t cycles) override
    {
        pumpAdc(cycles);
        if (addr >= 0x20u && addr <= 0xFFu)
            return ioRead(addr, cycles);
        if (addr >= 0x100u && addr < 0x900u)
            return sram[addr];
        if (addr >= 0x900u)
            ++unmappedReads;
        return 0;
    }

    uint16_t read16(uint32_t addr, uint64_t cycles) override
    {
        return static_cast<uint16_t>(read8(addr, cycles)
                                     | (static_cast<uint16_t>(read8(addr + 1u, cycles)) << 8));
    }

    uint32_t read32(uint32_t addr, uint64_t cycles) override
    {
        return static_cast<uint32_t>(read16(addr, cycles))
            | (static_cast<uint32_t>(read16(addr + 2u, cycles)) << 16);
    }

    void write8(uint32_t addr, uint8_t value, uint64_t cycles) override
    {
        pumpAdc(cycles);
        if (addr >= 0x20u && addr <= 0xFFu) {
            ioWrite(addr, value, cycles);
            return;
        }
        if (addr >= 0x100u && addr < 0x900u) {
            sram[addr] = value;
            return;
        }
        if (addr >= 0x900u)
            ++unmappedWrites;
    }

    void write16(uint32_t addr, uint16_t value, uint64_t cycles) override
    {
        write8(addr, static_cast<uint8_t>(value & 0xFFu), cycles);
        write8(addr + 1u, static_cast<uint8_t>(value >> 8), cycles);
    }

    void write32(uint32_t addr, uint32_t value, uint64_t cycles) override
    {
        write16(addr, static_cast<uint16_t>(value & 0xFFFFu), cycles);
        write16(addr + 2u, static_cast<uint16_t>(value >> 16), cycles);
    }

    uint16_t readProgram16(uint32_t byteAddress) override
    {
        if (byteAddress + 1u >= kFlashSize)
            return 0xFFFF;
        return static_cast<uint16_t>(flash[byteAddress]
                                     | (static_cast<uint16_t>(flash[byteAddress + 1u]) << 8));
    }

    uint8_t readProgram8(uint32_t byteAddress) override
    {
        return byteAddress < kFlashSize ? flash[byteAddress] : 0;
    }

    bool isExecutable(uint32_t byteAddress) const override { return byteAddress < kFlashSize; }

private:
    void pumpAdc(uint64_t cycles)
    {
        if (!adcBusy || cycles < adcDoneCycle)
            return;
        adcBusy = false;
        int code = static_cast<int>(std::lround(adcVolts / 3.3 * 1023.0));
        code = std::clamp(code, 0, 1023);
        adcData = static_cast<uint16_t>(code);
        adcsra = static_cast<uint8_t>((adcsra & ~0x40u) | 0x10u); // ADSC clear, ADIF set
    }

    uint8_t pinRegister(int p) const
    {
        uint8_t value = 0;
        for (int b = 0; b < 8; ++b) {
            const bool ddrBit = ((ddr[p] >> b) & 1u) != 0;
            const bool portBit = ((port[p] >> b) & 1u) != 0;
            bool level = portBit; // output value, or input with internal pull-up
            if (p == 3 && b == 2) // D2 button to GND with pull-up
                level = buttonPressed ? false : (portBit && !ddrBit);
            if (p == 2 && b == 0) // A0 analog input, no pull-up
                level = false;
            if (level)
                value = static_cast<uint8_t>(value | (1u << b));
        }
        return value;
    }

    uint8_t ioRead(uint32_t addr, uint64_t cycles)
    {
        switch (addr) {
        case 0x23:
            return pinRegister(1);
        case 0x24:
            return ddr[1];
        case 0x25:
            return port[1];
        case 0x26:
            return pinRegister(2);
        case 0x27:
            return ddr[2];
        case 0x28:
            return port[2];
        case 0x29:
            return pinRegister(3);
        case 0x2A:
            return ddr[3];
        case 0x2B:
            return port[3];
        case 0x78: // ADCL: reading clears ADIF
            pumpAdc(cycles);
            adcsra = static_cast<uint8_t>(adcsra & ~0x10u);
            return static_cast<uint8_t>(adcData & 0xFFu);
        case 0x79: // ADCH
            return static_cast<uint8_t>((adcData >> 8) & 0x03u);
        case 0x7A: // ADCSRA
            pumpAdc(cycles);
            return adcsra;
        case 0x7C: // ADMUX
            return admux;
        case 0xC0: // UCSR0A: UDRE | TXC | RXC
            return static_cast<uint8_t>(0x60u | (rxQueue.empty() ? 0u : 0x80u));
        case 0xC1:
            return 0x18u;
        case 0xC2:
            return 0x06u;
        case 0xC6: { // UDR0 read
            if (rxQueue.empty())
                return 0;
            const uint8_t value = rxQueue.front();
            rxQueue.pop_front();
            return value;
        }
        default:
            return 0;
        }
    }

    void ioWrite(uint32_t addr, uint8_t value, uint64_t cycles)
    {
        switch (addr) {
        case 0x23:
            port[1] = static_cast<uint8_t>(port[1] ^ value);
            updateOutputs(cycles);
            break;
        case 0x24:
            ddr[1] = value;
            updateOutputs(cycles);
            break;
        case 0x25:
            port[1] = value;
            ++portbWrites;
            updateOutputs(cycles);
            break;
        case 0x26:
            port[2] = static_cast<uint8_t>(port[2] ^ value);
            updateOutputs(cycles);
            break;
        case 0x27:
            ddr[2] = value;
            updateOutputs(cycles);
            break;
        case 0x28:
            port[2] = value;
            updateOutputs(cycles);
            break;
        case 0x29:
            port[3] = static_cast<uint8_t>(port[3] ^ value);
            updateOutputs(cycles);
            break;
        case 0x2A:
            ddr[3] = value;
            updateOutputs(cycles);
            break;
        case 0x2B:
            port[3] = value;
            updateOutputs(cycles);
            break;
        case 0x7A: { // ADCSRA
            ++csraWrites;
            pumpAdc(cycles);
            if (value & 0x10u)
                adcsra = static_cast<uint8_t>(adcsra & ~0x10u); // write 1 to clear ADIF
            adcsra = static_cast<uint8_t>((value & ~0x10u) | (adcsra & 0x10u));
            if ((adcsra & 0x80u) && (adcsra & 0x40u)) {
                adcBusy = true;
                adcDoneCycle = cycles + kAdcConversionCycles;
                adcsra = static_cast<uint8_t>(adcsra | 0x40u);
            }
            break;
        }
        case 0x7C:
            admux = value;
            break;
        case 0xC6: // UDR0 write -> transmit
            tx.push_back({cycles, value});
            break;
        default:
            break;
        }
    }

    void updateOutputs(uint64_t cycles)
    {
        const bool d9 = ((ddr[1] & (1u << 1)) != 0) && ((port[1] & (1u << 1)) != 0);
        const bool d13 = ((ddr[1] & (1u << 5)) != 0) && ((port[1] & (1u << 5)) != 0);
        const bool buz = ((ddr[1] & (1u << 0)) != 0) && ((port[1] & (1u << 0)) != 0);
        if (d9 != ledD9On) {
            ledD9On = d9;
            ledD9Edges.push_back({cycles, d9});
        }
        if (d13 != ledD13On) {
            ledD13On = d13;
            ledD13Edges.push_back({cycles, d13});
        }
        if (buz != buzzerOn) {
            buzzerOn = buz;
            buzzerEdges.push_back({cycles, buz});
        }
    }
};

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

void runFor(AvrCpu& cpu, uint64_t cycles)
{
    const uint64_t target = cpu.cycles() + cycles;
    while (cpu.cycles() < target) {
        if (cpu.faulted() || cpu.halted())
            return;
        const uint64_t remaining = target - cpu.cycles();
        const uint64_t chunk = std::min<uint64_t>(remaining, 2000000);
        const uint64_t used = cpu.run(chunk);
        if (used == 0)
            return;
    }
}

std::vector<uint64_t> edgeCyclesIn(const std::vector<Edge>& edges, uint64_t from, uint64_t to)
{
    std::vector<uint64_t> out;
    for (const Edge& e : edges) {
        if (e.cycle >= from && e.cycle <= to)
            out.push_back(e.cycle);
    }
    return out;
}

double averageIntervalMs(const std::vector<uint64_t>& cycles)
{
    if (cycles.size() < 2)
        return -1.0;
    double total = 0.0;
    for (size_t i = 1; i < cycles.size(); ++i)
        total += static_cast<double>(cycles[i] - cycles[i - 1]);
    return total / static_cast<double>(cycles.size() - 1) / static_cast<double>(kCyclesPerMs);
}

size_t countOccurrences(const std::string& haystack, const std::string& needle)
{
    if (needle.empty())
        return 0;
    size_t count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

struct Checker {
    int checks = 0;
    int failures = 0;

    void check(bool condition, const std::string& name, const std::string& detail = {})
    {
        ++checks;
        if (condition) {
            std::printf("[PASS] %s%s%s\n", name.c_str(), detail.empty() ? "" : " -- ",
                        detail.c_str());
        } else {
            ++failures;
            std::printf("[FAIL] %s%s%s\n", name.c_str(), detail.empty() ? "" : " -- ",
                        detail.c_str());
        }
    }
};

// ---------------------------------------------------------------------------
// Scenario
// ---------------------------------------------------------------------------

} // namespace

int main(int argc, char** argv)
{
    std::string hexPath;
    if (argc > 1) {
        hexPath = argv[1];
    } else {
        const char* env = std::getenv("UNO_FIRMWARE");
        if (env && *env)
            hexPath = env;
        else if (std::ifstream("firmware.hex").good())
            hexPath = "firmware.hex";
        else
            hexPath = "firmware/demos/uno-counter/firmware.hex";
    }

    std::vector<uint8_t> image;
    std::string error;
    if (!parseIntelHex(hexPath, image, error)) {
        std::printf("[FAIL] load firmware: %s\n", error.c_str());
        return 2;
    }
    if (image.size() > UnoBus::kFlashSize) {
        std::printf("[FAIL] firmware too large: %zu bytes\n", image.size());
        return 2;
    }

    UnoBus bus;
    bus.loadImage(image);
    AvrCpu cpu;
    cpu.reset(bus);

    Checker c;
    std::printf("uno-counter firmware validation\n");
    std::printf("--------------------------------\n");
    std::printf("image: %s -> %zu bytes (%zu words), crc32=%s\n", hexPath.c_str(), image.size(),
                image.size() / 2, toHex32(crc32(image)).c_str());
    std::printf("CPU: %s (%s), 16 MHz\n\n", cpu.coreName().toUtf8().constData(),
                cpu.architecture().toUtf8().constData());

    c.check(!cpu.faulted() && cpu.pc() == 0, "core resets cleanly at word 0");
    c.check(cpu.architecture() == QStringLiteral("avr")
                && cpu.coreName() == QStringLiteral("ATmega328P (AVR)"),
            "core reports avr / ATmega328P (AVR)");

    // ------------------------------------------------------------------
    // Phase 0: boot with ADC0 = 512 (1.65 V) -> 1.7 V, period 660 ms.
    // ------------------------------------------------------------------
    bus.setAdcCode(512);
    runFor(cpu, msToCycles(900.0));
    c.check(!cpu.faulted(), "no fault during boot + 900 ms blink (ADC=512)",
            cpu.faulted() ? cpu.faultMessage().toStdString() : "");

    const std::string bootTx = bus.txString();
    c.check(bootTx.rfind("Arduino Uno ready @ 16 MHz\r\n", 0) == 0,
            "boot banner is the first USART0 output",
            "prefix=\"" + bootTx.substr(0, 32) + "\"");
    c.check(countOccurrences(bootTx, "Arduino Uno ready @ 16 MHz\r\n") == 1,
            "boot banner printed exactly once");

    const size_t status512 = countOccurrences(bootTx, "ADC0=512 (1.7 V), period=660 ms\r\n");
    c.check(status512 >= 2, "periodic status reports ADC0=512 as 1.7 V, period=660 ms",
            std::to_string(status512) + " status line(s) in 900 ms");

    const std::vector<uint64_t> d9Boot = edgeCyclesIn(bus.ledD9Edges, 0, msToCycles(900.0));
    const double avgBoot = averageIntervalMs(d9Boot);
    c.check(d9Boot.size() >= 3, "D9 LED toggles while ADC=512",
            std::to_string(d9Boot.size()) + " edges");
    c.check(avgBoot > 300.0 && avgBoot < 365.0, "half period is ~330 ms for period=660 ms",
            "measured " + (avgBoot > 0 ? std::to_string(avgBoot).substr(0, 5) + " ms" : std::string("n/a")));
    c.check(!bus.buzzerOn && bus.buzzerEdges.empty(), "buzzer stays off while no button is pressed");

    // ------------------------------------------------------------------
    // Phase 1: ADC0 = 0 -> 0.0 V, period 120 ms (half ~60 ms).
    // ------------------------------------------------------------------
    bus.setAdcCode(0);
    const uint64_t t1 = cpu.cycles();
    runFor(cpu, msToCycles(900.0));
    c.check(!cpu.faulted(), "no fault during ADC=0 phase",
            cpu.faulted() ? cpu.faultMessage().toStdString() : "");
    const std::string tx1 = bus.txString();
    const size_t status0 = countOccurrences(tx1, "ADC0=0 (0.0 V), period=120 ms\r\n");
    c.check(status0 >= 2, "periodic status reports ADC0=0 as 0.0 V, period=120 ms",
            std::to_string(status0) + " status line(s)");
    const std::vector<uint64_t> d9Fast
        = edgeCyclesIn(bus.ledD9Edges, t1 + msToCycles(150.0), t1 + msToCycles(900.0));
    const double avgFast = averageIntervalMs(d9Fast);
    c.check(d9Fast.size() >= 6, "D9 LED toggles rapidly while ADC=0",
            std::to_string(d9Fast.size()) + " edges in 750 ms");
    c.check(avgFast > 54.0 && avgFast < 68.0, "half period is ~60 ms for period=120 ms",
            "measured " + (avgFast > 0 ? std::to_string(avgFast).substr(0, 5) + " ms" : std::string("n/a")));

    // ------------------------------------------------------------------
    // Phase 1b: ADC0 = 256 -> 0.8 V, period 380 ms (intermediate mapping).
    // ------------------------------------------------------------------
    bus.setAdcCode(256);
    runFor(cpu, msToCycles(400.0));
    c.check(!cpu.faulted(), "no fault during ADC=256 phase");
    const std::string tx1b = bus.txString();
    const size_t status256 = countOccurrences(tx1b, "ADC0=256 (0.8 V), period=380 ms\r\n");
    c.check(status256 >= 1, "periodic status reports ADC0=256 as 0.8 V, period=380 ms",
            std::to_string(status256) + " status line(s)");

    // ------------------------------------------------------------------
    // Phase 2: ADC0 = 1023 (3.3 V) -> period 1200 ms (half ~600 ms).
    // ------------------------------------------------------------------
    bus.setAdcCode(1023);
    const uint64_t t2 = cpu.cycles();
    runFor(cpu, msToCycles(1500.0));
    c.check(!cpu.faulted(), "no fault during ADC=1023 phase",
            cpu.faulted() ? cpu.faultMessage().toStdString() : "");
    const std::string tx2 = bus.txString();
    const size_t status1023 = countOccurrences(tx2, "ADC0=1023 (3.3 V), period=1200 ms\r\n");
    c.check(status1023 >= 2, "periodic status reports ADC0=1023 as 3.3 V, period=1200 ms",
            std::to_string(status1023) + " status line(s)");
    const std::vector<uint64_t> d9Slow = edgeCyclesIn(bus.ledD9Edges, t2, t2 + msToCycles(1500.0));
    const double avgSlow = averageIntervalMs(d9Slow);
    c.check(d9Slow.size() >= 2, "D9 LED toggles slowly while ADC=1023",
            std::to_string(d9Slow.size()) + " edges in 1500 ms");
    c.check(avgSlow > 560.0 && avgSlow < 650.0, "half period is ~600 ms for period=1200 ms",
            "measured " + (avgSlow > 0 ? std::to_string(avgSlow).substr(0, 5) + " ms" : std::string("n/a")));

    // ------------------------------------------------------------------
    // Phase 3: button press/release, hold behavior and press counter.
    // ------------------------------------------------------------------
    bus.setAdcCode(512);
    runFor(cpu, msToCycles(350.0));
    c.check(!cpu.faulted(), "no fault before button phase");

    const size_t pressMark = bus.tx.size();
    const uint64_t tPress = cpu.cycles();
    bus.setButton(true);
    runFor(cpu, msToCycles(80.0));

    c.check(bus.buzzerOn, "buzzer on while the button is held");
    c.check(bus.ledD9On && bus.ledD13On, "D9 and D13 held on while the button is held");
    c.check(bus.txStringFrom(pressMark).find("Button pressed, count=1\r\n") != std::string::npos,
            "press event prints 'Button pressed, count=1'",
            "\"" + bus.txStringFrom(pressMark).substr(0, 64) + "...\"");
    const size_t pressIdx = bus.findTx(pressMark, "Button pressed, count=1\r\n");
    const uint64_t pressMsgLatency = pressIdx != std::string::npos ? bus.tx[pressIdx].cycle - tPress : 0;
    c.check(pressIdx != std::string::npos && pressMsgLatency <= msToCycles(60.0),
            "press detected and reported within 60 ms", formatMs(pressMsgLatency));

    uint64_t buzzerOnCycle = 0;
    for (const Edge& e : bus.buzzerEdges) {
        if (e.on && e.cycle >= tPress) {
            buzzerOnCycle = e.cycle;
            break;
        }
    }
    c.check(buzzerOnCycle != 0 && buzzerOnCycle - tPress <= msToCycles(60.0),
            "buzzer responds to the press within 60 ms",
            buzzerOnCycle != 0 ? formatMs(buzzerOnCycle - tPress) : "no buzzer edge");

    const size_t edgesHeld = bus.ledD9Edges.size();
    const size_t pressMsgsBefore = countOccurrences(bus.txString(), "Button pressed");
    runFor(cpu, msToCycles(250.0));
    c.check(bus.buzzerOn && bus.ledD9On && bus.ledD13On, "LEDs and buzzer stay on for the whole hold");
    c.check(bus.ledD9Edges.size() == edgesHeld, "LEDs do not blink while the button is held",
            std::to_string(bus.ledD9Edges.size() - edgesHeld) + " unexpected edge(s)");
    c.check(countOccurrences(bus.txString(), "Button pressed") == pressMsgsBefore,
            "press event is reported only once per press");

    const size_t releaseMark = bus.tx.size();
    const uint64_t tRelease = cpu.cycles();
    bus.setButton(false);
    runFor(cpu, msToCycles(80.0));
    c.check(!bus.buzzerOn, "buzzer off after release");
    c.check(bus.ledD9On && bus.ledD13On, "LEDs stay on immediately after release");
    c.check(bus.txStringFrom(releaseMark).find("Button released\r\n") != std::string::npos,
            "release event prints 'Button released'",
            "\"" + bus.txStringFrom(releaseMark).substr(0, 64) + "...\"");
    const size_t releaseIdx = bus.findTx(releaseMark, "Button released\r\n");
    const uint64_t releaseLatency
        = releaseIdx != std::string::npos ? bus.tx[releaseIdx].cycle - tRelease : 0;
    c.check(releaseIdx != std::string::npos && releaseLatency <= msToCycles(60.0),
            "release detected and reported within 60 ms", formatMs(releaseLatency));

    const size_t edgesAfterRelease = bus.ledD9Edges.size();
    runFor(cpu, msToCycles(550.0));
    c.check(bus.ledD9Edges.size() > edgesAfterRelease, "LED blinking resumes after release",
            std::to_string(bus.ledD9Edges.size() - edgesAfterRelease) + " edge(s) in 550 ms");

    const size_t press2Mark = bus.tx.size();
    bus.setButton(true);
    runFor(cpu, msToCycles(80.0));
    c.check(bus.txStringFrom(press2Mark).find("Button pressed, count=2\r\n") != std::string::npos,
            "second press reports count=2");
    bus.setButton(false);
    runFor(cpu, msToCycles(80.0));
    c.check(bus.txStringFrom(press2Mark).find("Button released\r\n") != std::string::npos,
            "second release is reported");

    // ------------------------------------------------------------------
    // Phase 4: USART0 RX echo.
    // ------------------------------------------------------------------
    const size_t rxMark = bus.tx.size();
    const uint64_t tInject = cpu.cycles();
    bus.injectRx("XYZ!");
    runFor(cpu, msToCycles(150.0));
    const std::string echoText = bus.txStringFrom(rxMark);
    c.check(echoText.find("XYZ!") != std::string::npos, "USART0 RX bytes are echoed back",
            "\"" + echoText.substr(0, 80) + "\"");
    c.check(bus.rxQueue.empty(), "USART0 receive queue is drained");
    const size_t echoIdx = bus.findTx(rxMark, "XYZ!");
    const uint64_t echoLatency = echoIdx != std::string::npos ? bus.tx[echoIdx].cycle - tInject : 0;
    c.check(echoIdx != std::string::npos && echoLatency <= msToCycles(80.0),
            "RX echo completes within 80 ms", formatMs(echoLatency));

    // ------------------------------------------------------------------
    // Final invariants.
    // ------------------------------------------------------------------
    c.check(!cpu.faulted(), "no fault after the full run",
            cpu.faulted() ? cpu.faultMessage().toStdString() : "");
    c.check(!cpu.halted(), "core is still running (no SLEEP/BREAK)");
    c.check(cpu.pc() < UnoBus::kFlashSize, "PC remains inside the 32 KiB flash",
            "pc=0x" + toHex32(cpu.pc()).substr(2));
    c.check(bus.unmappedWrites == 0, "no data writes outside ATmega328P data space",
            std::to_string(bus.unmappedWrites) + " write(s)");
    c.check(bus.unmappedReads == 0, "no data reads outside ATmega328P data space",
            std::to_string(bus.unmappedReads) + " read(s)");

    bool ledsInSync = bus.ledD9Edges.size() == bus.ledD13Edges.size();
    for (size_t i = 0; ledsInSync && i < bus.ledD9Edges.size(); ++i) {
        ledsInSync = bus.ledD9Edges[i].cycle == bus.ledD13Edges[i].cycle
            && bus.ledD9Edges[i].on == bus.ledD13Edges[i].on;
    }
    c.check(ledsInSync, "D9 and D13 blink in lockstep",
            std::to_string(bus.ledD9Edges.size()) + " edges each");

    // ------------------------------------------------------------------
    // Summary of observed behavior.
    // ------------------------------------------------------------------
    std::printf("\nObservations\n");
    std::printf("------------\n");
    std::printf("simulated time      : %.2f s (%llu cycles)\n",
                static_cast<double>(cpu.cycles()) / static_cast<double>(kCyclesPerSecond),
                static_cast<unsigned long long>(cpu.cycles()));
    std::printf("USART0 TX bytes     : %zu\n", bus.tx.size());
    std::printf("LED D9 edges        : %zu (D13: %zu), buzzer edges: %zu\n", bus.ledD9Edges.size(),
                bus.ledD13Edges.size(), bus.buzzerEdges.size());
    std::printf("PORTB writes        : %llu (ADCSRA writes: %llu)\n",
                static_cast<unsigned long long>(bus.portbWrites),
                static_cast<unsigned long long>(bus.csraWrites));
    std::printf("blink half period   : ADC=512 %.2f ms (target 330), ADC=0 %.2f ms (target 60), "
                "ADC=1023 %.2f ms (target 600)\n",
                avgBoot, avgFast, avgSlow);
    std::printf("button latency      : press %s, release %s\n", formatMs(pressMsgLatency).c_str(),
                formatMs(releaseLatency).c_str());
    std::printf("status lines        : ADC=512 %zu, ADC=0 %zu, ADC=256 %zu, ADC=1023 %zu\n",
                status512, status0, status256, status1023);
    std::printf("--------------------------------\n");
    std::printf("%d checks, %d failures\n", c.checks, c.failures);
    return c.failures == 0 ? 0 : 1;
}
