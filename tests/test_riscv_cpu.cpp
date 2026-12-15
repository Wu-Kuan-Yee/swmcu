// SPDX-License-Identifier: MIT
//
// Standalone tests for swmcu::sim::RiscvCpu (RV32I + Zicsr + RV32M).
//
// The test binary has no dependency beyond Qt6::Core (for QString/QVariantMap
// in the CpuCore interface). It contains:
//   * a MockBus with 128 KiB flash, 32 KiB SRAM and bus-access counters,
//   * instruction encoders and a small program builder (no assembler needed),
//   * unit tests for every RV32I/Zicsr/RV32M operation, faults, resets and
//     cycle accounting,
//   * an integration test for the GD32VF103 blinky firmware (run with
//     `--firmware firmware/demos/gd32-blinky/firmware.hex`) that models the
//     GPIO and USART0 registers of the machine layer.
//
// Build it out of tree (for example in /tmp/swmcu-riscv-test) from a small
// CMakeLists that compiles this file and src/sim/cpu_riscv.cpp against
// Qt6::Core, then run:
//   ./test_riscv_cpu
//   ./test_riscv_cpu --firmware firmware/demos/gd32-blinky/firmware.hex
//
// Exit status is 0 when every check passes.

#include "../src/sim/cpu_riscv.h"

#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using swmcu::sim::Bus;
using swmcu::sim::CpuCore;
using swmcu::sim::RiscvCpu;

static_assert(std::is_default_constructible_v<RiscvCpu>, "RiscvCpu must be default constructible");
static_assert(std::is_final_v<RiscvCpu>, "RiscvCpu must be final");
static_assert(std::is_base_of_v<CpuCore, RiscvCpu>, "RiscvCpu must implement CpuCore");

namespace {

// ---------------------------------------------------------------------------
// Tiny check framework
// ---------------------------------------------------------------------------

int g_checks = 0;
int g_failures = 0;

std::string hex32(uint32_t value)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08x", value);
    return std::string(buffer);
}

void fail(const std::string& message)
{
    ++g_failures;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
}

void check(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        fail(message);
    }
}

void checkU32(uint32_t actual, uint32_t expected, const std::string& what)
{
    ++g_checks;
    if (actual != expected) {
        std::ostringstream out;
        out << what << ": expected " << hex32(expected) << ", got " << hex32(actual);
        fail(out.str());
    }
}

void checkU64(uint64_t actual, uint64_t expected, const std::string& what)
{
    ++g_checks;
    if (actual != expected) {
        std::ostringstream out;
        out << what << ": expected " << expected << ", got " << actual;
        fail(out.str());
    }
}

void checkContains(const QString& text, const char* needle, const std::string& what)
{
    check(text.contains(QString::fromLatin1(needle)),
          what + ": expected to contain \"" + needle + "\", got \"" + text.toStdString() + "\"");
}

void runTest(const char* name, const std::function<void()>& body)
{
    const int failuresBefore = g_failures;
    try {
        body();
    } catch (const std::exception& error) {
        fail(std::string("unexpected exception in ") + name + ": " + error.what());
    } catch (...) {
        fail(std::string("unexpected non-standard exception in ") + name);
    }
    if (g_failures == failuresBefore) {
        std::printf("  ok   %s\n", name);
    } else {
        std::printf("  FAIL %s\n", name);
    }
}

// ---------------------------------------------------------------------------
// Memory map constants shared by the test bus and the demo bus
// ---------------------------------------------------------------------------

constexpr uint32_t kFlashBase = 0x08000000u;
constexpr uint32_t kFlashSize = 128u * 1024u;
constexpr uint32_t kSramBase = 0x20000000u;
constexpr uint32_t kSramSize = 32u * 1024u;

// ---------------------------------------------------------------------------
// Instruction encoders (RV32I + Zicsr + RV32M)
// ---------------------------------------------------------------------------

constexpr uint32_t encodeR(uint32_t funct7, uint32_t rs2, uint32_t rs1, uint32_t funct3, uint32_t rd,
                           uint32_t opcode)
{
    return ((funct7 & 0x7Fu) << 25) | ((rs2 & 0x1Fu) << 20) | ((rs1 & 0x1Fu) << 15)
        | ((funct3 & 0x7u) << 12) | ((rd & 0x1Fu) << 7) | (opcode & 0x7Fu);
}

constexpr uint32_t encodeI(int32_t imm, uint32_t rs1, uint32_t funct3, uint32_t rd, uint32_t opcode)
{
    return (((static_cast<uint32_t>(imm) & 0xFFFu) << 20) | ((rs1 & 0x1Fu) << 15)
            | ((funct3 & 0x7u) << 12) | ((rd & 0x1Fu) << 7) | (opcode & 0x7Fu));
}

constexpr uint32_t encodeS(int32_t imm, uint32_t rs2, uint32_t rs1, uint32_t funct3, uint32_t opcode)
{
    const uint32_t u = static_cast<uint32_t>(imm);
    return (((u >> 5) & 0x7Fu) << 25) | ((rs2 & 0x1Fu) << 20) | ((rs1 & 0x1Fu) << 15)
        | ((funct3 & 0x7u) << 12) | ((u & 0x1Fu) << 7) | (opcode & 0x7Fu);
}

constexpr uint32_t encodeB(int32_t imm, uint32_t rs2, uint32_t rs1, uint32_t funct3, uint32_t opcode)
{
    const uint32_t u = static_cast<uint32_t>(imm);
    return (((u >> 12) & 0x1u) << 31) | (((u >> 5) & 0x3Fu) << 25) | ((rs2 & 0x1Fu) << 20)
        | ((rs1 & 0x1Fu) << 15) | ((funct3 & 0x7u) << 12) | (((u >> 1) & 0xFu) << 8)
        | (((u >> 11) & 0x1u) << 7) | (opcode & 0x7Fu);
}

constexpr uint32_t encodeU(uint32_t imm20, uint32_t rd, uint32_t opcode)
{
    return (imm20 & 0xFFFFF000u) | ((rd & 0x1Fu) << 7) | (opcode & 0x7Fu);
}

constexpr uint32_t encodeJ(int32_t imm, uint32_t rd, uint32_t opcode)
{
    const uint32_t u = static_cast<uint32_t>(imm);
    return (((u >> 20) & 0x1u) << 31) | (((u >> 1) & 0x3FFu) << 21) | (((u >> 11) & 0x1u) << 20)
        | (((u >> 12) & 0xFFu) << 12) | ((rd & 0x1Fu) << 7) | (opcode & 0x7Fu);
}

constexpr uint32_t encodeCsr(uint32_t csr, uint32_t rs1OrZimm, uint32_t funct3, uint32_t rd)
{
    return ((csr & 0xFFFu) << 20) | ((rs1OrZimm & 0x1Fu) << 15) | ((funct3 & 0x7u) << 12)
        | ((rd & 0x1Fu) << 7) | 0x73u;
}

// CSR addresses used by the tests.
constexpr uint32_t kCsrMstatus = 0x300u;
constexpr uint32_t kCsrMisa = 0x301u;
constexpr uint32_t kCsrMtvec = 0x305u;
constexpr uint32_t kCsrMepc = 0x341u;
constexpr uint32_t kCsrMcause = 0x342u;
constexpr uint32_t kCsrMtval = 0x343u;
constexpr uint32_t kCsrMcycle = 0xB00u;
constexpr uint32_t kCsrMcycleh = 0xB80u;
constexpr uint32_t kCsrMhartid = 0xF14u;

// ---------------------------------------------------------------------------
// Program builder
// ---------------------------------------------------------------------------

// Builds a program image starting at the flash base. Instructions are appended
// in order; pc() returns the address of the next instruction to be appended.
class Program {
public:
    Program& raw(uint32_t word)
    {
        words_.push_back(word);
        return *this;
    }

    uint32_t pc() const { return kFlashBase + 4u * static_cast<uint32_t>(words_.size()); }
    uint32_t instructionCount() const { return static_cast<uint32_t>(words_.size()); }
    const std::vector<uint32_t>& words() const { return words_; }

    Program& nop() { return addi(0, 0, 0); }

    // U-type and jumps.
    Program& lui(uint32_t rd, uint32_t upperValue) { return raw(encodeU(upperValue, rd, 0x37u)); }
    Program& auipc(uint32_t rd, uint32_t upperValue) { return raw(encodeU(upperValue, rd, 0x17u)); }
    Program& jal(uint32_t rd, int32_t offset) { return raw(encodeJ(offset, rd, 0x6Fu)); }
    Program& jalr(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 0u, rd, 0x67u)); }

    // Conditional branches.
    Program& beq(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 0u, 0x63u)); }
    Program& bne(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 1u, 0x63u)); }
    Program& blt(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 4u, 0x63u)); }
    Program& bge(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 5u, 0x63u)); }
    Program& bltu(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 6u, 0x63u)); }
    Program& bgeu(uint32_t rs1, uint32_t rs2, int32_t offset) { return raw(encodeB(offset, rs2, rs1, 7u, 0x63u)); }

    // Loads.
    Program& lb(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 0u, rd, 0x03u)); }
    Program& lh(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 1u, rd, 0x03u)); }
    Program& lw(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 2u, rd, 0x03u)); }
    Program& lbu(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 4u, rd, 0x03u)); }
    Program& lhu(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 5u, rd, 0x03u)); }

    // Stores: sb/sh/sw source register first, then base register and offset.
    Program& sb(uint32_t rs2, uint32_t rs1, int32_t imm) { return raw(encodeS(imm, rs2, rs1, 0u, 0x23u)); }
    Program& sh(uint32_t rs2, uint32_t rs1, int32_t imm) { return raw(encodeS(imm, rs2, rs1, 1u, 0x23u)); }
    Program& sw(uint32_t rs2, uint32_t rs1, int32_t imm) { return raw(encodeS(imm, rs2, rs1, 2u, 0x23u)); }

    // OP-IMM.
    Program& addi(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 0u, rd, 0x13u)); }
    Program& slti(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 2u, rd, 0x13u)); }
    Program& sltiu(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 3u, rd, 0x13u)); }
    Program& xori(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 4u, rd, 0x13u)); }
    Program& ori(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 6u, rd, 0x13u)); }
    Program& andi(uint32_t rd, uint32_t rs1, int32_t imm) { return raw(encodeI(imm, rs1, 7u, rd, 0x13u)); }
    Program& slli(uint32_t rd, uint32_t rs1, uint32_t shamt)
    {
        return raw(encodeI(static_cast<int32_t>(shamt & 0x1Fu), rs1, 1u, rd, 0x13u));
    }
    Program& srli(uint32_t rd, uint32_t rs1, uint32_t shamt)
    {
        return raw(encodeI(static_cast<int32_t>(shamt & 0x1Fu), rs1, 5u, rd, 0x13u));
    }
    Program& srai(uint32_t rd, uint32_t rs1, uint32_t shamt)
    {
        return raw(encodeI(static_cast<int32_t>(0x400u | (shamt & 0x1Fu)), rs1, 5u, rd, 0x13u));
    }

    // OP (register-register).
    Program& add(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 0u, rd, 0x33u)); }
    Program& sub(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x20u, rs2, rs1, 0u, rd, 0x33u)); }
    Program& sll(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 1u, rd, 0x33u)); }
    Program& slt(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 2u, rd, 0x33u)); }
    Program& sltu(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 3u, rd, 0x33u)); }
    Program& xor_(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 4u, rd, 0x33u)); }
    Program& srl(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 5u, rd, 0x33u)); }
    Program& sra(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x20u, rs2, rs1, 5u, rd, 0x33u)); }
    Program& or_(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 6u, rd, 0x33u)); }
    Program& and_(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x00u, rs2, rs1, 7u, rd, 0x33u)); }

    // RV32M.
    Program& mul(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 0u, rd, 0x33u)); }
    Program& mulh(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 1u, rd, 0x33u)); }
    Program& mulhsu(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 2u, rd, 0x33u)); }
    Program& mulhu(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 3u, rd, 0x33u)); }
    Program& div(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 4u, rd, 0x33u)); }
    Program& divu(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 5u, rd, 0x33u)); }
    Program& rem(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 6u, rd, 0x33u)); }
    Program& remu(uint32_t rd, uint32_t rs1, uint32_t rs2) { return raw(encodeR(0x01u, rs2, rs1, 7u, rd, 0x33u)); }

    // Zicsr.
    Program& csrrw(uint32_t rd, uint32_t csr, uint32_t rs1) { return raw(encodeCsr(csr, rs1, 1u, rd)); }
    Program& csrrs(uint32_t rd, uint32_t csr, uint32_t rs1) { return raw(encodeCsr(csr, rs1, 2u, rd)); }
    Program& csrrc(uint32_t rd, uint32_t csr, uint32_t rs1) { return raw(encodeCsr(csr, rs1, 3u, rd)); }
    Program& csrrwi(uint32_t rd, uint32_t csr, uint32_t zimm) { return raw(encodeCsr(csr, zimm, 5u, rd)); }
    Program& csrrsi(uint32_t rd, uint32_t csr, uint32_t zimm) { return raw(encodeCsr(csr, zimm, 6u, rd)); }
    Program& csrrci(uint32_t rd, uint32_t csr, uint32_t zimm) { return raw(encodeCsr(csr, zimm, 7u, rd)); }
    Program& csrr(uint32_t rd, uint32_t csr) { return csrrs(rd, csr, 0u); }
    Program& csrw(uint32_t csr, uint32_t rs1) { return csrrw(0u, csr, rs1); }

    // SYSTEM / MISC-MEM.
    Program& fence() { return raw(encodeI(0, 0, 0u, 0, 0x0Fu)); }
    Program& fencei() { return raw(encodeI(0, 0, 1u, 0, 0x0Fu)); }
    Program& ecall() { return raw(0x00000073u); }
    Program& ebreak() { return raw(0x00100073u); }
    Program& wfi() { return raw(0x10500073u); }

    // Loads a 32-bit constant using one or two instructions (ADDI or
    // LUI [+ ADDI]). Every emitted instruction costs one cycle.
    Program& loadImm(uint32_t rd, uint32_t value)
    {
        const int32_t signedValue = std::bit_cast<int32_t>(value);
        if (signedValue >= -2048 && signedValue <= 2047) {
            return addi(rd, 0, signedValue);
        }
        if ((value & 0xFFFu) == 0u) {
            return lui(rd, value);
        }
        const uint32_t high = ((value + 0x800u) >> 12) & 0xFFFFFu;
        const uint32_t low = value - (high << 12);
        lui(rd, high << 12);
        return addi(rd, rd, static_cast<int32_t>(low));
    }

private:
    std::vector<uint32_t> words_;
};

// ---------------------------------------------------------------------------
// MockBus: flash (read-only for the CPU) + SRAM, with access counters
// ---------------------------------------------------------------------------

class MockBus final : public Bus {
public:
    MockBus()
        : flash_(kFlashSize, 0u)
        , sram_(kSramSize, 0u)
    {
    }

    uint32_t bootAddress() const override { return bootAddress_; }
    void setBootAddress(uint32_t address) { bootAddress_ = address; }

    bool isExecutable(uint32_t address) const override { return inFlash(address) || inSram(address); }

    uint8_t read8(uint32_t address, uint64_t cycles) override
    {
        ++read8Count;
        lastReadCycles = cycles;
        return rawRead8(address);
    }

    uint16_t read16(uint32_t address, uint64_t cycles) override
    {
        ++read16Count;
        lastReadCycles = cycles;
        return static_cast<uint16_t>(rawRead8(address) | (static_cast<uint16_t>(rawRead8(address + 1u)) << 8));
    }

    uint32_t read32(uint32_t address, uint64_t cycles) override
    {
        ++read32Count;
        lastReadCycles = cycles;
        return static_cast<uint32_t>(rawRead8(address)) | (static_cast<uint32_t>(rawRead8(address + 1u)) << 8)
            | (static_cast<uint32_t>(rawRead8(address + 2u)) << 16)
            | (static_cast<uint32_t>(rawRead8(address + 3u)) << 24);
    }

    void write8(uint32_t address, uint8_t value, uint64_t cycles) override
    {
        ++write8Count;
        lastWriteCycles = cycles;
        rawWrite8(address, value);
    }

    void write16(uint32_t address, uint16_t value, uint64_t cycles) override
    {
        ++write16Count;
        lastWriteCycles = cycles;
        rawWrite8(address, static_cast<uint8_t>(value & 0xFFu));
        rawWrite8(address + 1u, static_cast<uint8_t>(value >> 8));
    }

    void write32(uint32_t address, uint32_t value, uint64_t cycles) override
    {
        ++write32Count;
        lastWriteCycles = cycles;
        for (uint32_t i = 0; i < 4u; ++i) {
            rawWrite8(address + i, static_cast<uint8_t>((value >> (8u * i)) & 0xFFu));
        }
    }

    uint16_t readProgram16(uint32_t byteAddress) override
    {
        return static_cast<uint16_t>(rawRead8(byteAddress) | (static_cast<uint16_t>(rawRead8(byteAddress + 1u)) << 8));
    }

    uint8_t readProgram8(uint32_t byteAddress) override { return rawRead8(byteAddress); }

    // Test helpers. poke*/loadWords fill either flash or SRAM; CPU stores only
    // reach SRAM (flash is read-only for the core, as on real hardware).
    void loadWords(uint32_t address, const std::vector<uint32_t>& words)
    {
        for (std::size_t i = 0; i < words.size(); ++i) {
            const uint32_t word = words[i];
            for (uint32_t b = 0; b < 4u; ++b) {
                poke8(address + 4u * static_cast<uint32_t>(i) + b, static_cast<uint8_t>((word >> (8u * b)) & 0xFFu));
            }
        }
    }

    void poke8(uint32_t address, uint8_t value)
    {
        if (inFlash(address)) {
            flash_[static_cast<std::size_t>(address - kFlashBase)] = value;
        } else if (inSram(address)) {
            sram_[static_cast<std::size_t>(address - kSramBase)] = value;
        }
    }

    uint8_t peek8(uint32_t address) const { return rawRead8(address); }

    uint32_t peek32(uint32_t address) const
    {
        return static_cast<uint32_t>(rawRead8(address)) | (static_cast<uint32_t>(rawRead8(address + 1u)) << 8)
            | (static_cast<uint32_t>(rawRead8(address + 2u)) << 16)
            | (static_cast<uint32_t>(rawRead8(address + 3u)) << 24);
    }

    void clearCounters()
    {
        read8Count = 0;
        read16Count = 0;
        read32Count = 0;
        write8Count = 0;
        write16Count = 0;
        write32Count = 0;
        lastReadCycles = 0;
        lastWriteCycles = 0;
    }

    uint32_t read8Count = 0;
    uint32_t read16Count = 0;
    uint32_t read32Count = 0;
    uint32_t write8Count = 0;
    uint32_t write16Count = 0;
    uint32_t write32Count = 0;
    uint64_t lastReadCycles = 0;
    uint64_t lastWriteCycles = 0;

private:
    static bool inFlash(uint32_t address) { return address >= kFlashBase && (address - kFlashBase) < kFlashSize; }
    static bool inSram(uint32_t address) { return address >= kSramBase && (address - kSramBase) < kSramSize; }

    uint8_t rawRead8(uint32_t address) const
    {
        if (inFlash(address)) {
            return flash_[static_cast<std::size_t>(address - kFlashBase)];
        }
        if (inSram(address)) {
            return sram_[static_cast<std::size_t>(address - kSramBase)];
        }
        return 0u;
    }

    void rawWrite8(uint32_t address, uint8_t value)
    {
        if (inSram(address)) {
            sram_[static_cast<std::size_t>(address - kSramBase)] = value;
        }
        // Flash writes from the CPU are ignored, matching the machine layer.
    }

    std::vector<uint8_t> flash_;
    std::vector<uint8_t> sram_;
    uint32_t bootAddress_ = kFlashBase;
};

// A bus whose accesses throw, used to prove run() never lets exceptions escape.
class ThrowingBus final : public Bus {
public:
    bool throwOnWrite = false;

    uint32_t bootAddress() const override { return kFlashBase; }

    uint8_t read8(uint32_t, uint64_t) override { throw std::runtime_error("synthetic bus read failure"); }
    uint16_t read16(uint32_t, uint64_t) override { throw std::runtime_error("synthetic bus read failure"); }
    uint32_t read32(uint32_t, uint64_t) override
    {
        if (throwOnWrite) {
            // SW x0, 0(x0): the subsequent data write throws.
            return encodeS(0, 0, 0, 2u, 0x23u);
        }
        throw std::runtime_error("synthetic bus read failure");
    }
    void write8(uint32_t, uint8_t, uint64_t) override { throw std::runtime_error("synthetic bus write failure"); }
    void write16(uint32_t, uint16_t, uint64_t) override { throw std::runtime_error("synthetic bus write failure"); }
    void write32(uint32_t, uint32_t, uint64_t) override { throw std::runtime_error("synthetic bus write failure"); }
    uint16_t readProgram16(uint32_t) override { return 0u; }
    uint8_t readProgram8(uint32_t) override { return 0u; }
};

// ---------------------------------------------------------------------------
// Fixture and register helpers
// ---------------------------------------------------------------------------

struct Fixture {
    MockBus bus;
    RiscvCpu cpu;

    void load(const Program& program)
    {
        bus.loadWords(kFlashBase, program.words());
        cpu.reset(bus);
    }
};

void checkRegs(const RiscvCpu& cpu, std::initializer_list<std::pair<uint32_t, uint32_t>> expected,
               const std::string& context)
{
    const QVariantMap state = cpu.debugState();
    for (const auto& item : expected) {
        const uint32_t actual = state.value(QStringLiteral("x%1").arg(item.first)).toUInt();
        ++g_checks;
        if (actual != item.second) {
            std::ostringstream out;
            out << context << " x" << item.first << ": expected " << hex32(item.second) << ", got " << hex32(actual);
            fail(out.str());
        }
    }
}

void checkReg(const RiscvCpu& cpu, uint32_t index, uint32_t expected, const std::string& context)
{
    checkRegs(cpu, { { index, expected } }, context);
}

// ---------------------------------------------------------------------------
// Unit tests
// ---------------------------------------------------------------------------

void testIdentityAndReset()
{
    RiscvCpu unconfigured;
    check(unconfigured.architecture() == QStringLiteral("riscv"), "architecture() is \"riscv\"");
    check(unconfigured.coreName() == QStringLiteral("RV32I (GD32VF103)"), "coreName() is \"RV32I (GD32VF103)\"");
    checkU64(unconfigured.run(16u), 0u, "run() before reset returns 0");
    check(!unconfigured.halted() && !unconfigured.faulted(), "unconfigured core is not halted or faulted");

    Fixture f;
    Program p;
    p.addi(1, 0, 7);
    p.wfi();
    f.load(p);

    checkU32(f.cpu.pc(), kFlashBase, "reset pc = bootAddress");
    checkU64(f.cpu.cycles(), 0u, "reset cycles = 0");
    check(!f.cpu.halted(), "reset clears halted");
    check(!f.cpu.faulted(), "reset clears faulted");
    check(f.cpu.faultMessage().isEmpty(), "reset clears faultMessage");

    const QVariantMap state = f.cpu.debugState();
    check(state.size() == 34, "debugState has 34 keys (x0..x31, pc, cycles)");
    for (int i = 0; i < 32; ++i) {
        const QString key = QStringLiteral("x%1").arg(i);
        check(state.contains(key), "debugState contains " + key.toStdString());
        checkU32(state.value(key).toUInt(), 0u, "reset value of " + key.toStdString());
    }
    checkU32(state.value(QStringLiteral("pc")).toUInt(), kFlashBase, "debugState pc");
    checkU64(state.value(QStringLiteral("cycles")).toULongLong(), 0u, "debugState cycles");

    checkU64(f.cpu.run(0u), 0u, "run(0) returns 0");
    checkU64(f.cpu.cycles(), 0u, "run(0) executes nothing");

    const uint64_t used = f.cpu.run(100u);
    checkU64(used, 2u, "run returns cycles of ADDI + WFI");
    checkU64(f.cpu.cycles(), 2u, "cycles after ADDI + WFI");
    check(f.cpu.halted(), "WFI sets halted");
    check(!f.cpu.faulted(), "WFI does not fault");
    checkU32(f.cpu.pc(), kFlashBase + 8u, "pc advances past WFI");
    checkReg(f.cpu, 1, 7u, "identity program");
    checkU64(f.cpu.run(100u), 0u, "run() after halt returns 0");
    checkU64(f.cpu.cycles(), 2u, "cycles unchanged after halted run");

    // Reset clears registers, flags and the cycle counter.
    f.cpu.reset(f.bus);
    check(!f.cpu.halted() && !f.cpu.faulted(), "second reset clears flags");
    checkU64(f.cpu.cycles(), 0u, "second reset clears cycles");
    checkU32(f.cpu.pc(), kFlashBase, "second reset restores pc");
    checkReg(f.cpu, 1, 0u, "second reset clears registers");

    // The core follows Bus::bootAddress().
    Fixture custom;
    custom.bus.setBootAddress(kFlashBase + 0x100u);
    Program q;
    q.addi(2, 0, 9);
    q.wfi();
    custom.bus.loadWords(kFlashBase + 0x100u, q.words());
    custom.cpu.reset(custom.bus);
    checkU32(custom.cpu.pc(), kFlashBase + 0x100u, "reset pc follows bus bootAddress");
    checkU64(custom.cpu.run(10u), 2u, "custom boot program cycles");
    checkReg(custom.cpu, 2, 9u, "custom boot program");

    // Boot from SRAM: both flash and SRAM are executable on the machine.
    Fixture sramBoot;
    sramBoot.bus.setBootAddress(kSramBase + 0x40u);
    Program r;
    r.addi(1, 0, 11);
    r.wfi();
    sramBoot.bus.loadWords(kSramBase + 0x40u, r.words());
    sramBoot.cpu.reset(sramBoot.bus);
    checkU32(sramBoot.cpu.pc(), kSramBase + 0x40u, "reset pc follows bootAddress into SRAM");
    checkU64(sramBoot.cpu.run(10u), 2u, "SRAM boot program cycles");
    check(sramBoot.cpu.halted() && !sramBoot.cpu.faulted(), "SRAM boot program halts cleanly");
    checkReg(sramBoot.cpu, 1, 11u, "SRAM boot program register");
}

void testLuiAuipc()
{
    Fixture f;
    Program p;
    p.lui(1, 0xABCDE000u);
    p.lui(0, 0xFFFFF000u); // x0 is hardwired zero
    p.auipc(2, 0x00001000u); // pc 0x08000008 + 0x1000 = 0x08001008
    p.auipc(3, 0xFFFFF000u); // pc 0x0800000C - 0x1000 = 0x07FFF00C
    p.lui(4, 0x80000000u);
    p.auipc(5, 0x00000000u); // pc 0x08000014
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(100u), 7u, "LUI/AUIPC program cycles");
    check(f.cpu.halted() && !f.cpu.faulted(), "LUI/AUIPC program halts cleanly");
    checkRegs(f.cpu,
              { { 0, 0u },
                { 1, 0xABCDE000u },
                { 2, 0x08001008u },
                { 3, 0x07FFF00Cu },
                { 4, 0x80000000u },
                { 5, 0x08000014u } },
              "LUI/AUIPC");
}

void testAluImmediate()
{
    Fixture f;
    Program p;
    p.addi(1, 0, -1); // 0xFFFFFFFF
    p.addi(2, 0, 0);
    p.addi(3, 0, 1);
    p.addi(4, 0, 31);
    p.addi(5, 0, 33);
    p.slli(6, 3, 31); // 0x80000000
    p.srai(7, 6, 1); // 0xC0000000
    p.srli(8, 6, 1); // 0x40000000
    p.slli(9, 3, 0); // 1
    p.srai(10, 5, 1); // 33 >> 1 = 16
    p.srl(11, 6, 4); // x4 = 31 -> 1
    p.sra(12, 6, 4); // x4 = 31 -> 0xFFFFFFFF
    p.sll(13, 3, 5); // x5 = 33, low 5 bits = 1 -> 2
    p.addi(14, 0, -8);
    p.srai(15, 14, 2); // 0xFFFFFFFE
    p.srli(16, 14, 2); // 0x3FFFFFFE
    p.slti(17, 14, 0); // 1
    p.slti(18, 14, -9); // -8 < -9 -> 0
    p.sltiu(19, 14, 1); // 0xFFFFFFF8 < 1 -> 0
    p.sltiu(20, 3, -1); // 1 < 0xFFFFFFFF -> 1
    p.xori(21, 14, -1); // 7
    p.ori(22, 0, 0x555);
    p.andi(23, 1, -16); // 0xFFFFFFF0
    p.lui(24, 0x80000000u);
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 25u, "ALU-immediate program cycles");
    check(f.cpu.halted() && !f.cpu.faulted(), "ALU-immediate program halts cleanly");
    checkRegs(f.cpu,
              { { 1, 0xFFFFFFFFu },
                { 2, 0u },
                { 3, 1u },
                { 4, 31u },
                { 5, 33u },
                { 6, 0x80000000u },
                { 7, 0xC0000000u },
                { 8, 0x40000000u },
                { 9, 1u },
                { 10, 16u },
                { 11, 1u },
                { 12, 0xFFFFFFFFu },
                { 13, 2u },
                { 14, 0xFFFFFFF8u },
                { 15, 0xFFFFFFFEu },
                { 16, 0x3FFFFFFEu },
                { 17, 1u },
                { 18, 0u },
                { 19, 0u },
                { 20, 1u },
                { 21, 7u },
                { 22, 0x555u },
                { 23, 0xFFFFFFF0u },
                { 24, 0x80000000u } },
              "ALU-immediate");
}

void testAluRegister()
{
    Fixture f;
    Program p;
    p.addi(1, 0, -7); // 0xFFFFFFF9
    p.addi(2, 0, 3);
    p.add(3, 1, 2); // -4
    p.sub(4, 1, 2); // -10
    p.add(5, 2, 1); // -4
    p.sub(6, 2, 1); // 10
    p.sll(7, 2, 2); // 3 << 3 = 24
    p.srl(8, 1, 2); // 0x1FFFFFFF
    p.sra(9, 1, 2); // 0xFFFFFFFF
    p.slt(10, 1, 2); // 1
    p.slt(11, 2, 1); // 0
    p.sltu(12, 1, 2); // 0
    p.sltu(13, 2, 1); // 1
    p.xor_(14, 1, 2); // 0xFFFFFFFA
    p.or_(15, 1, 2); // 0xFFFFFFFB
    p.and_(16, 1, 2); // 1
    p.add(17, 2, 0);
    p.sub(18, 0, 2); // 0xFFFFFFFD
    p.addi(19, 0, 31);
    p.sll(20, 2, 19); // 0x80000000
    p.srl(21, 20, 19); // 1
    p.sra(22, 20, 19); // 0xFFFFFFFF
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 23u, "ALU-register program cycles");
    check(f.cpu.halted() && !f.cpu.faulted(), "ALU-register program halts cleanly");
    checkRegs(f.cpu,
              { { 3, 0xFFFFFFFCu },
                { 4, 0xFFFFFFF6u },
                { 5, 0xFFFFFFFCu },
                { 6, 10u },
                { 7, 24u },
                { 8, 0x1FFFFFFFu },
                { 9, 0xFFFFFFFFu },
                { 10, 1u },
                { 11, 0u },
                { 12, 0u },
                { 13, 1u },
                { 14, 0xFFFFFFFAu },
                { 15, 0xFFFFFFFBu },
                { 16, 1u },
                { 17, 3u },
                { 18, 0xFFFFFFFDu },
                { 19, 31u },
                { 20, 0x80000000u },
                { 21, 1u },
                { 22, 0xFFFFFFFFu } },
              "ALU-register");
}

struct BranchOutcome {
    bool taken = false;
    uint64_t branchCycles = 0;
};

// Emits: setup(x1=a, x2=b); branch; addi x5, x0, 1 (fall-through); addi x6, x0, 2
// (target at branchPc + 8); wfi. Runs the setup, then the branch with a 1-cycle
// budget, and verifies the target, cycle cost and the fall-through marker.
BranchOutcome runBranchCase(uint32_t funct3, uint32_t a, uint32_t b)
{
    Fixture f;
    Program p;
    p.loadImm(1, a);
    p.loadImm(2, b);
    const uint32_t branchPc = p.pc();
    p.raw(encodeB(8, 2, 1, funct3, 0x63u));
    p.addi(5, 0, 1);
    p.addi(6, 0, 2);
    p.wfi();
    f.load(p);

    const uint64_t setupCycles = (branchPc - kFlashBase) / 4u;
    checkU64(f.cpu.run(setupCycles), setupCycles, "branch setup cycles");
    checkU32(f.cpu.pc(), branchPc, "pc at branch after setup");

    BranchOutcome outcome;
    outcome.branchCycles = f.cpu.run(1u);
    const bool taken = f.cpu.pc() == branchPc + 8u;
    outcome.taken = taken;
    checkU32(f.cpu.pc(), taken ? branchPc + 8u : branchPc + 4u, "branch target pc");
    checkU64(outcome.branchCycles, taken ? 2u : 1u, "branch cycle cost (2 taken, 1 not taken)");

    f.cpu.run(1000u);
    check(f.cpu.halted() && !f.cpu.faulted(), "branch program halts cleanly");
    checkRegs(f.cpu, { { 5, taken ? 0u : 1u }, { 6, 2u } }, "branch fall-through/target markers");
    return outcome;
}

void checkBranch(uint32_t funct3, uint32_t a, uint32_t b, bool expectedTaken, const char* name)
{
    const BranchOutcome outcome = runBranchCase(funct3, a, b);
    ++g_checks;
    if (outcome.taken != expectedTaken) {
        std::ostringstream out;
        out << "branch " << name << " a=" << hex32(a) << " b=" << hex32(b) << ": expected "
            << (expectedTaken ? "taken" : "not taken") << ", got " << (outcome.taken ? "taken" : "not taken");
        fail(out.str());
    }
}

void testBranches()
{
    checkBranch(0u, 5u, 5u, true, "BEQ equal");
    checkBranch(0u, 5u, 6u, false, "BEQ not equal");
    checkBranch(1u, 5u, 6u, true, "BNE not equal");
    checkBranch(1u, 5u, 5u, false, "BNE equal");
    checkBranch(4u, 0xFFFFFFFFu, 1u, true, "BLT -1 < 1");
    checkBranch(4u, 1u, 0xFFFFFFFFu, false, "BLT 1 < -1");
    checkBranch(4u, 0x80000000u, 0x7FFFFFFFu, true, "BLT INT_MIN < INT_MAX");
    checkBranch(4u, 5u, 5u, false, "BLT equal");
    checkBranch(5u, 1u, 0xFFFFFFFFu, true, "BGE 1 >= -1");
    checkBranch(5u, 0xFFFFFFFFu, 1u, false, "BGE -1 >= 1");
    checkBranch(5u, 5u, 5u, true, "BGE equal");
    checkBranch(6u, 1u, 0xFFFFFFFFu, true, "BLTU 1 < 0xFFFFFFFF");
    checkBranch(6u, 0xFFFFFFFFu, 1u, false, "BLTU 0xFFFFFFFF < 1");
    checkBranch(6u, 5u, 5u, false, "BLTU equal");
    checkBranch(7u, 0xFFFFFFFFu, 1u, true, "BGEU 0xFFFFFFFF >= 1");
    checkBranch(7u, 1u, 0xFFFFFFFFu, false, "BGEU 1 >= 0xFFFFFFFF");
    checkBranch(7u, 5u, 5u, true, "BGEU equal");
}

void testBranchLoop()
{
    Fixture f;
    Program p;
    p.addi(1, 0, 0); // sum
    p.addi(2, 0, 10); // counter
    p.add(1, 1, 2); // loop: sum += counter
    p.addi(2, 2, -1);
    p.bne(2, 0, -8);
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 42u, "sum 1..10 loop cycles");
    check(f.cpu.halted() && !f.cpu.faulted(), "sum loop halts cleanly");
    checkRegs(f.cpu, { { 1, 55u }, { 2, 0u } }, "sum 1..10 loop");
}

void testJumps()
{
    // JAL forward: target and link register, 2-cycle cost, skipped instruction.
    {
        Fixture f;
        Program p;
        p.jal(1, 8);
        p.addi(5, 0, 1);
        p.addi(6, 0, 2);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1u), 2u, "JAL forward cost");
        checkU32(f.cpu.pc(), kFlashBase + 8u, "JAL forward target");
        checkReg(f.cpu, 1, kFlashBase + 4u, "JAL link register");
        checkU64(f.cpu.run(1u), 1u, "instruction after JAL target");
        checkReg(f.cpu, 6, 2u, "JAL target instruction ran");
        f.cpu.run(10u);
        check(f.cpu.halted(), "JAL forward program halts");
        checkReg(f.cpu, 5, 0u, "JAL skipped fall-through instruction");
    }

    // JAL backward: loop back to an earlier instruction.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 0);
        p.addi(1, 1, 1);
        p.jal(2, -4); // target 0x08000004, x2 = 0x0800000C
        f.load(p);

        checkU64(f.cpu.run(1u), 1u, "JAL backward: setup instruction");
        checkU64(f.cpu.run(1u), 1u, "JAL backward: loop body");
        checkReg(f.cpu, 1, 1u, "JAL backward: loop body ran");
        checkU64(f.cpu.run(1u), 2u, "JAL backward cost");
        checkU32(f.cpu.pc(), kFlashBase + 4u, "JAL backward target");
        checkReg(f.cpu, 2, kFlashBase + 0x0Cu, "JAL backward link register");
        checkU64(f.cpu.run(2u), 3u, "JAL backward second iteration budget");
        checkReg(f.cpu, 1, 2u, "JAL backward second iteration");
        checkU32(f.cpu.pc(), kFlashBase + 4u, "JAL backward loops again");
    }

    // JALR: clears bit 0 of the target and writes the link register.
    {
        Fixture f;
        Program p;
        p.auipc(5, 0); // x5 = 0x08000000
        p.addi(5, 5, 13); // x5 = 0x0800000D
        p.jalr(6, 5, 0); // target 0x0800000C, x6 = 0x0800000C
        p.addi(7, 0, 5);
        p.addi(8, 0, 6);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(2u), 2u, "JALR setup cycles");
        checkU32(f.cpu.pc(), kFlashBase + 8u, "JALR pc after setup");
        checkU64(f.cpu.run(1u), 2u, "JALR cost");
        checkU32(f.cpu.pc(), kFlashBase + 0x0Cu, "JALR clears bit 0 of target");
        checkReg(f.cpu, 6, kFlashBase + 0x0Cu, "JALR link register");
        f.cpu.run(10u);
        check(f.cpu.halted() && !f.cpu.faulted(), "JALR program halts cleanly");
        checkRegs(f.cpu, { { 7, 5u }, { 8, 6u } }, "JALR target path");
    }

    // JALR with rd == rs1: target is computed from the old register value.
    {
        Fixture f;
        Program p;
        p.auipc(5, 0);
        p.addi(5, 5, 13);
        p.jalr(5, 5, 0); // target 0x0800000C, x5 = 0x0800000C
        p.addi(7, 0, 5);
        p.wfi();
        f.load(p);

        f.cpu.run(2u);
        checkU64(f.cpu.run(1u), 2u, "JALR rd==rs1 cost");
        checkU32(f.cpu.pc(), kFlashBase + 0x0Cu, "JALR rd==rs1 target");
        checkReg(f.cpu, 5, kFlashBase + 0x0Cu, "JALR rd==rs1 link wins over old base");
        f.cpu.run(10u);
        checkReg(f.cpu, 7, 5u, "JALR rd==rs1 target instruction ran");
        check(!f.cpu.faulted(), "JALR rd==rs1 does not fault");
    }

    // JALR with a negative immediate.
    {
        Fixture f;
        Program p;
        p.auipc(5, 0);
        p.addi(5, 5, 16);
        p.jalr(6, 5, -4); // target 0x0800000C
        p.addi(7, 0, 5);
        p.wfi();
        f.load(p);

        f.cpu.run(2u);
        checkU64(f.cpu.run(1u), 2u, "JALR negative offset cost");
        checkU32(f.cpu.pc(), kFlashBase + 0x0Cu, "JALR negative offset target");
        checkReg(f.cpu, 6, kFlashBase + 0x0Cu, "JALR negative offset link");
        f.cpu.run(10u);
        checkReg(f.cpu, 7, 5u, "JALR negative offset target instruction ran");
    }

    // JALR to a misaligned target (bit 1 set after clearing bit 0) faults.
    {
        Fixture f;
        Program p;
        p.auipc(5, 0);
        p.addi(5, 5, 11); // 0x0800000B -> bit 0 cleared -> 0x0800000A
        p.jalr(6, 5, 0);
        p.addi(7, 0, 5);
        f.load(p);

        checkU64(f.cpu.run(2u), 2u, "misaligned JALR setup cycles");
        checkU64(f.cpu.run(10u), 1u, "misaligned JALR counts 1 cycle");
        check(f.cpu.faulted() && !f.cpu.halted(), "misaligned JALR target faults");
        checkContains(f.cpu.faultMessage(), "Misaligned", "misaligned JALR message");
        checkU32(f.cpu.pc(), kFlashBase + 8u, "pc stays at misaligned JALR");
        checkU64(f.cpu.cycles(), 3u, "cycles after misaligned JALR");
        checkReg(f.cpu, 6, 0u, "misaligned JALR does not write the link register");
        checkReg(f.cpu, 7, 0u, "misaligned JALR target does not execute");
    }

    // JAL to a misaligned target faults.
    {
        Fixture f;
        Program p;
        p.jal(1, 6); // target 0x08000006
        p.addi(5, 0, 1);
        f.load(p);

        checkU64(f.cpu.run(10u), 1u, "misaligned JAL counts 1 cycle");
        check(f.cpu.faulted(), "misaligned JAL target faults");
        checkContains(f.cpu.faultMessage(), "Misaligned", "misaligned JAL message");
        checkU32(f.cpu.pc(), kFlashBase, "pc stays at misaligned JAL");
        checkReg(f.cpu, 1, 0u, "misaligned JAL does not write the link register");
    }

    // A taken branch with a misaligned target faults; a not-taken branch with
    // a misaligned target does not.
    {
        Fixture f;
        Program p;
        p.beq(0, 0, 6);
        f.load(p);

        checkU64(f.cpu.run(10u), 1u, "misaligned taken branch counts 1 cycle");
        check(f.cpu.faulted(), "misaligned taken branch target faults");
        checkContains(f.cpu.faultMessage(), "Misaligned", "misaligned branch message");
        checkU32(f.cpu.pc(), kFlashBase, "pc stays at misaligned branch");
    }
    {
        Fixture f;
        Program p;
        p.bne(0, 0, 6); // not taken: target is never used
        p.addi(1, 0, 3);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 3u, "not-taken misaligned branch cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "not-taken misaligned branch does not fault");
        checkReg(f.cpu, 1, 3u, "not-taken misaligned branch falls through");
    }

    // JALR to an unmapped address: the jump completes, the next fetch faults.
    {
        Fixture f;
        Program p;
        p.lui(5, 0x10000000u);
        p.jalr(1, 5, 0);
        f.load(p);

        checkU64(f.cpu.run(1u), 1u, "JALR-to-unmapped setup");
        checkU64(f.cpu.run(1u), 2u, "JALR-to-unmapped jump cost");
        checkU32(f.cpu.pc(), 0x10000000u, "JALR-to-unmapped target pc");
        checkReg(f.cpu, 1, kFlashBase + 8u, "JALR-to-unmapped link register");
        check(!f.cpu.faulted(), "JALR-to-unmapped does not fault until the fetch");

        const uint64_t used = f.cpu.run(10u);
        checkU64(used, 0u, "unmapped fetch consumes no cycles");
        check(f.cpu.faulted(), "fetch from unmapped target faults");
        checkContains(f.cpu.faultMessage(), "instruction fetch from unmapped address 0x10000000",
                      "unmapped fetch message");
        checkU32(f.cpu.pc(), 0x10000000u, "pc stays at unmapped fetch address");
        checkU64(f.cpu.cycles(), 3u, "cycles unchanged by the fetch fault");
        checkU64(f.cpu.run(10u), 0u, "run after fetch fault returns 0");
    }

    // JAL to an unmapped address (0x08000000 - 1 MiB): same deferred-fetch fault.
    {
        Fixture f;
        Program p;
        p.jal(1, -0x100000); // target 0x07F00000
        f.load(p);

        checkU64(f.cpu.run(1u), 2u, "JAL-to-unmapped cost");
        checkU32(f.cpu.pc(), 0x07F00000u, "JAL-to-unmapped target pc");
        checkReg(f.cpu, 1, kFlashBase + 4u, "JAL-to-unmapped link register");
        check(!f.cpu.faulted(), "JAL-to-unmapped does not fault until the fetch");

        checkU64(f.cpu.run(1u), 0u, "JAL-to-unmapped fetch consumes no cycles");
        check(f.cpu.faulted(), "fetch after JAL to unmapped target faults");
        checkContains(f.cpu.faultMessage(), "instruction fetch from unmapped address 0x07f00000",
                      "JAL unmapped fetch message");
    }
}

void testLoads()
{
    Fixture f;
    const uint32_t data = kSramBase + 0x100u;
    const uint8_t bytes[] = { 0x80, 0x7F, 0xFF, 0x00, 0x01, 0x02, 0x03, 0x04, 0x00, 0x80, 0x34, 0x12 };
    for (uint32_t i = 0; i < sizeof(bytes); ++i) {
        f.bus.poke8(data + i, bytes[i]);
    }

    Program p;
    p.loadImm(1, data); // LUI + ADDI
    p.lw(2, 1, 0); // 0x00FF7F80
    p.lw(3, 1, 4); // 0x04030201
    p.lw(4, 1, 8); // 0x12348000
    p.lh(5, 1, 0); // 0x00007F80
    p.lh(6, 1, 2); // 0x000000FF
    p.lh(7, 1, 8); // 0xFFFF8000
    p.lh(8, 1, 10); // 0x00001234
    p.lb(9, 1, 0); // 0xFFFFFF80
    p.lb(10, 1, 1); // 0x0000007F
    p.lb(11, 1, 2); // 0xFFFFFFFF
    p.lb(12, 1, 3); // 0x00000000
    p.lbu(13, 1, 0); // 0x00000080
    p.lbu(14, 1, 2); // 0x000000FF
    p.lhu(15, 1, 0); // 0x00007F80
    p.lhu(16, 1, 8); // 0x00008000
    p.lhu(17, 1, 2); // 0x000000FF
    p.lw(18, 1, 1); // 0x0100FF7F (unaligned)
    p.lw(19, 1, 2); // 0x020100FF (half-aligned)
    p.lw(20, 1, 3); // 0x03020100 (unaligned)
    p.lh(21, 1, 1); // 0xFFFFFF7F (unaligned)
    p.lh(22, 1, 3); // 0x00000100 (unaligned)
    p.lh(23, 1, 9); // 0x00003480 (unaligned)
    p.lbu(24, 1, 9); // 0x00000080
    p.lw(0, 1, 0); // load into x0 is discarded
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 51u, "load program cycles (2 setup + 24 loads * 2 + WFI)");
    check(f.cpu.halted() && !f.cpu.faulted(), "load program halts cleanly");
    checkRegs(f.cpu,
              { { 0, 0u },
                { 1, data },
                { 2, 0x00FF7F80u },
                { 3, 0x04030201u },
                { 4, 0x12348000u },
                { 5, 0x00007F80u },
                { 6, 0x000000FFu },
                { 7, 0xFFFF8000u },
                { 8, 0x00001234u },
                { 9, 0xFFFFFF80u },
                { 10, 0x0000007Fu },
                { 11, 0xFFFFFFFFu },
                { 12, 0x00000000u },
                { 13, 0x00000080u },
                { 14, 0x000000FFu },
                { 15, 0x00007F80u },
                { 16, 0x00008000u },
                { 17, 0x000000FFu },
                { 18, 0x0100FF7Fu },
                { 19, 0x020100FFu },
                { 20, 0x03020100u },
                { 21, 0xFFFFFF7Fu },
                { 22, 0x00000100u },
                { 23, 0x00003480u },
                { 24, 0x00000080u } },
              "loads");
}

void testStores()
{
    Fixture f;
    f.bus.loadWords(kSramBase + 0x30u, { 0xDEADBEEFu });

    Program p;
    p.loadImm(1, kSramBase); // LUI x1, 0x20000000 (single instruction)
    p.addi(2, 0, 0x123);
    p.sw(2, 1, 0); // 0x20000000: 23 01 00 00
    p.addi(3, 0, -2); // 0xFFFFFFFE
    p.sw(3, 1, 4); // 0x20000004: FE FF FF FF
    p.addi(4, 0, 0x5A);
    p.sb(4, 1, 8); // 0x20000008: 5A
    p.sh(3, 1, 10); // 0x2000000A: FE FF
    p.sw(3, 1, 0x11); // unaligned word at 0x20000011
    p.sh(2, 1, 0x21); // unaligned half at 0x20000021
    p.sb(2, 1, 0x23); // byte at 0x20000023
    p.sw(0, 1, 0x30); // store zero over 0xDEADBEEF
    p.lw(5, 1, 0);
    p.lw(6, 1, 4);
    p.lw(7, 1, 0x11);
    p.lb(8, 1, 8);
    p.lhu(9, 1, 10);
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 31u, "store program cycles");
    check(f.cpu.halted() && !f.cpu.faulted(), "store program halts cleanly");
    checkRegs(f.cpu,
              { { 5, 0x00000123u }, { 6, 0xFFFFFFFEu }, { 7, 0xFFFFFFFEu }, { 8, 0x0000005Au }, { 9, 0x0000FFFEu } },
              "stores and read-back");

    checkU32(f.bus.peek32(kSramBase + 0x00u), 0x00000123u, "aligned SW");
    checkU32(f.bus.peek32(kSramBase + 0x04u), 0xFFFFFFFEu, "second SW");
    checkU32(f.bus.peek8(kSramBase + 0x08u), 0x5Au, "SB at +8");
    checkU32(f.bus.peek8(kSramBase + 0x09u), 0x00u, "byte above SB untouched");
    checkU32(f.bus.peek32(kSramBase + 0x0Au), 0x0000FFFEu, "SH at +10");
    checkU32(f.bus.peek8(kSramBase + 0x10u), 0x00u, "byte below unaligned SW untouched");
    checkU32(f.bus.peek8(kSramBase + 0x11u), 0xFEu, "unaligned SW byte 0");
    checkU32(f.bus.peek8(kSramBase + 0x12u), 0xFFu, "unaligned SW byte 1");
    checkU32(f.bus.peek8(kSramBase + 0x13u), 0xFFu, "unaligned SW byte 2");
    checkU32(f.bus.peek8(kSramBase + 0x14u), 0xFFu, "unaligned SW byte 3");
    checkU32(f.bus.peek8(kSramBase + 0x21u), 0x23u, "unaligned SH byte 0");
    checkU32(f.bus.peek8(kSramBase + 0x22u), 0x01u, "unaligned SH byte 1");
    checkU32(f.bus.peek8(kSramBase + 0x23u), 0x23u, "SB after unaligned SH");
    checkU32(f.bus.peek32(kSramBase + 0x30u), 0x00000000u, "SW x0 stores zero");
}

struct AccessCounts {
    uint32_t read8 = 0;
    uint32_t read16 = 0;
    uint32_t read32 = 0;
    uint32_t write8 = 0;
    uint32_t write16 = 0;
    uint32_t write32 = 0;
};

AccessCounts runAccessProgram(const Program& program, uint64_t* lastReadCycles = nullptr,
                              uint64_t* lastWriteCycles = nullptr)
{
    Fixture f;
    f.load(program);
    f.bus.clearCounters();
    f.cpu.run(1000u);
    check(!f.cpu.faulted(), "access-width program does not fault");
    if (lastReadCycles != nullptr) {
        *lastReadCycles = f.bus.lastReadCycles;
    }
    if (lastWriteCycles != nullptr) {
        *lastWriteCycles = f.bus.lastWriteCycles;
    }
    return { f.bus.read8Count, f.bus.read16Count, f.bus.read32Count,
             f.bus.write8Count, f.bus.write16Count, f.bus.write32Count };
}

void checkAccessCounts(const AccessCounts& actual, const AccessCounts& expected, const std::string& context)
{
    checkU32(actual.read8, expected.read8, context + " read8 count");
    checkU32(actual.read16, expected.read16, context + " read16 count");
    checkU32(actual.read32, expected.read32, context + " read32 count");
    checkU32(actual.write8, expected.write8, context + " write8 count");
    checkU32(actual.write16, expected.write16, context + " write16 count");
    checkU32(actual.write32, expected.write32, context + " write32 count");
}

Program loadAccessProgram(uint32_t funct3, int32_t offset)
{
    Program p;
    p.lui(1, kSramBase);
    p.raw(encodeI(offset, 1, funct3, 2, 0x03u)); // load x2, offset(x1)
    p.wfi();
    return p;
}

Program storeAccessProgram(uint32_t funct3, int32_t offset)
{
    Program p;
    p.lui(1, kSramBase);
    p.raw(encodeS(offset, 0, 1, funct3, 0x23u)); // store x0, offset(x1)
    p.wfi();
    return p;
}

void testLoadStoreAccessWidths()
{
    // Each program has 3 instructions, so the instruction fetches account for
    // three read32 calls; the remaining accesses belong to the load/store.
    checkAccessCounts(runAccessProgram(loadAccessProgram(2u, 0)), { 0, 0, 4, 0, 0, 0 }, "aligned LW");
    checkAccessCounts(runAccessProgram(loadAccessProgram(1u, 0)), { 0, 1, 3, 0, 0, 0 }, "aligned LH");
    checkAccessCounts(runAccessProgram(loadAccessProgram(0u, 0)), { 1, 0, 3, 0, 0, 0 }, "aligned LB");
    checkAccessCounts(runAccessProgram(loadAccessProgram(4u, 0)), { 1, 0, 3, 0, 0, 0 }, "aligned LBU");
    checkAccessCounts(runAccessProgram(loadAccessProgram(5u, 0)), { 0, 1, 3, 0, 0, 0 }, "aligned LHU");

    // Misaligned loads are composed from narrower aligned accesses or bytes.
    checkAccessCounts(runAccessProgram(loadAccessProgram(2u, 1)), { 4, 0, 3, 0, 0, 0 }, "unaligned LW +1");
    checkAccessCounts(runAccessProgram(loadAccessProgram(2u, 2)), { 0, 2, 3, 0, 0, 0 }, "half-aligned LW +2");
    checkAccessCounts(runAccessProgram(loadAccessProgram(2u, 3)), { 4, 0, 3, 0, 0, 0 }, "unaligned LW +3");
    checkAccessCounts(runAccessProgram(loadAccessProgram(1u, 1)), { 2, 0, 3, 0, 0, 0 }, "unaligned LH +1");
    checkAccessCounts(runAccessProgram(loadAccessProgram(5u, 1)), { 2, 0, 3, 0, 0, 0 }, "unaligned LHU +1");

    checkAccessCounts(runAccessProgram(storeAccessProgram(2u, 0)), { 0, 0, 3, 0, 0, 1 }, "aligned SW");
    checkAccessCounts(runAccessProgram(storeAccessProgram(1u, 0)), { 0, 0, 3, 0, 1, 0 }, "aligned SH");
    checkAccessCounts(runAccessProgram(storeAccessProgram(0u, 0)), { 0, 0, 3, 1, 0, 0 }, "aligned SB");
    checkAccessCounts(runAccessProgram(storeAccessProgram(2u, 1)), { 0, 0, 3, 4, 0, 0 }, "unaligned SW +1");
    checkAccessCounts(runAccessProgram(storeAccessProgram(2u, 2)), { 0, 0, 3, 0, 2, 0 }, "half-aligned SW +2");
    checkAccessCounts(runAccessProgram(storeAccessProgram(2u, 3)), { 0, 0, 3, 4, 0, 0 }, "unaligned SW +3");
    checkAccessCounts(runAccessProgram(storeAccessProgram(1u, 1)), { 0, 0, 3, 2, 0, 0 }, "unaligned SH +1");

    // The bus receives the cycle count at the start of the accessing instruction.
    {
        Program p;
        p.lui(1, kSramBase); // cycles 0 -> 1
        p.sw(0, 1, 0); // starts at cycle 1, costs 2 -> 3
        p.lw(2, 1, 0); // starts at cycle 3, costs 2 -> 5
        Fixture f;
        f.load(p);
        f.bus.clearCounters();
        checkU64(f.cpu.run(5u), 5u, "timing program consumes 1 + 2 + 2 cycles");
        check(!f.cpu.faulted(), "timing program does not fault");
        checkU64(f.bus.lastWriteCycles, 1u, "store bus access sees start-of-instruction cycle");
        checkU64(f.bus.lastReadCycles, 3u, "load bus access sees start-of-instruction cycle");
    }

    // Unmapped data reads return 0 (the bus contract), without faulting.
    {
        Fixture f;
        Program p;
        p.lw(2, 0, 0); // address 0 is unmapped
        p.lw(3, 0, 0);
        p.lw(4, 0, 0);
        f.load(p);

        checkU64(f.cpu.run(5u), 6u, "run overshoots the budget to finish the current instruction");
        checkU64(f.cpu.cycles(), 6u, "cycles match the returned count");
        checkU32(f.cpu.pc(), kFlashBase + 12u, "pc after three loads");
        check(!f.cpu.faulted(), "unmapped data reads do not fault");
        checkRegs(f.cpu, { { 2, 0u }, { 3, 0u }, { 4, 0u } }, "loads from unmapped data return 0");
    }
}

void testMultiplyDivide()
{
    Fixture f;
    Program p;
    p.addi(1, 0, -3); // 0xFFFFFFFD
    p.addi(2, 0, 5);
    p.mul(3, 1, 2); // 0xFFFFFFF1
    p.mulh(4, 1, 2); // 0xFFFFFFFF
    p.lui(5, 0x80000000u);
    p.addi(6, 0, -1); // 0xFFFFFFFF
    p.mulh(7, 5, 6); // (-2^31) * (-1) -> high 0
    p.mulhsu(8, 6, 2); // (-1) * 5 -> high 0xFFFFFFFF
    p.mulhu(9, 6, 2); // 0xFFFFFFFF * 5 -> high 4
    p.mul(10, 6, 2); // low 0xFFFFFFFB
    p.mulhsu(11, 2, 6); // 5 * 0xFFFFFFFF -> high 4
    p.mulhu(12, 5, 5); // 0x80000000^2 -> high 0x40000000
    p.mul(13, 5, 5); // low 0
    p.div(14, 1, 2); // -3 / 5 = 0
    p.addi(15, 0, -7); // 0xFFFFFFF9
    p.div(16, 15, 2); // -7 / 5 = -1
    p.rem(17, 15, 2); // -7 % 5 = -2
    p.div(18, 2, 0); // division by zero -> -1
    p.rem(19, 2, 0); // remainder by zero -> dividend
    p.addi(20, 0, 7);
    p.divu(21, 6, 2); // 0xFFFFFFFF / 5 = 0x33333333
    p.remu(22, 6, 20); // 0xFFFFFFFF % 7 = 3
    p.div(23, 5, 6); // INT_MIN / -1 -> INT_MIN
    p.rem(24, 5, 6); // INT_MIN % -1 -> 0
    p.divu(25, 6, 6); // 1
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(1000u), 26u, "RV32M program cycles (M ops cost 1 cycle)");
    check(f.cpu.halted() && !f.cpu.faulted(), "RV32M program halts cleanly");
    checkRegs(f.cpu,
              { { 3, 0xFFFFFFF1u },
                { 4, 0xFFFFFFFFu },
                { 5, 0x80000000u },
                { 6, 0xFFFFFFFFu },
                { 7, 0x00000000u },
                { 8, 0xFFFFFFFFu },
                { 9, 0x00000004u },
                { 10, 0xFFFFFFFBu },
                { 11, 0x00000004u },
                { 12, 0x40000000u },
                { 13, 0x00000000u },
                { 14, 0x00000000u },
                { 15, 0xFFFFFFF9u },
                { 16, 0xFFFFFFFFu },
                { 17, 0xFFFFFFFEu },
                { 18, 0xFFFFFFFFu },
                { 19, 0x00000005u },
                { 20, 0x00000007u },
                { 21, 0x33333333u },
                { 22, 0x00000003u },
                { 23, 0x80000000u },
                { 24, 0x00000000u },
                { 25, 0x00000001u } },
              "RV32M");

    // Unsupported funct7 values in OP still fault.
    {
        Fixture bad;
        Program q;
        q.raw(encodeR(0x02u, 0, 0, 0u, 0, 0x33u));
        bad.load(q);
        checkU64(bad.cpu.run(10u), 1u, "unknown OP funct7 counts 1 cycle");
        check(bad.cpu.faulted(), "unknown OP funct7 faults");
        checkContains(bad.cpu.faultMessage(), "Illegal instruction", "unknown OP funct7 message");
    }
}

void testFenceAndMiscMem()
{
    Fixture f;
    Program p;
    p.addi(1, 0, 5);
    p.raw(0x0FF0000Fu); // FENCE rw, rw (pred/succ fields set)
    p.fencei(); // FENCE.I
    p.addi(2, 1, 1);
    p.wfi();
    f.load(p);

    checkU64(f.cpu.run(100u), 5u, "FENCE and FENCE.I each cost 1 cycle");
    check(f.cpu.halted() && !f.cpu.faulted(), "FENCE and FENCE.I are treated as NOPs");
    checkRegs(f.cpu, { { 1, 5u }, { 2, 6u } }, "FENCE program state");
}

void testCsrCycleReads()
{
    // mcycle reads the cycle count at the start of the reading instruction and
    // never includes its own cycle; rdcycle is csrrs rd, mcycle, x0.
    {
        Fixture f;
        Program p;
        p.csrr(1, kCsrMcycle); // reads 0
        p.csrr(2, kCsrMcycle); // reads 1
        p.nop(); // cycles 2 -> 3
        p.csrr(3, kCsrMcycle); // reads 3
        p.csrr(4, kCsrMcycleh); // high word is 0
        p.csrrs(5, kCsrMcycle, 0u); // explicit rdcycle, reads 5
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1u), 1u, "first rdcycle cost");
        checkReg(f.cpu, 1, 0u, "first rdcycle reads 0");
        checkU64(f.cpu.run(1u), 1u, "second rdcycle cost");
        checkReg(f.cpu, 2, 1u, "second rdcycle reads 1");

        checkU64(f.cpu.run(100u), 5u, "remaining CSR-cycle program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "CSR-cycle program halts cleanly");
        checkRegs(f.cpu,
                  { { 3, 3u }, { 4, 0u }, { 5, 5u } },
                  "mcycle / mcycleh / rdcycle values");
        checkU64(f.cpu.cycles(), 7u, "total cycles of CSR-cycle program");
    }

    // Writes to mcycle/mcycleh are ignored (the counter keeps running).
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 100); // cycles 0 -> 1
        p.csrw(kCsrMcycle, 1); // ignored, cycles 1 -> 2
        p.csrr(2, kCsrMcycle); // reads 2
        p.csrw(kCsrMcycleh, 1); // ignored, cycles 3 -> 4
        p.csrr(3, kCsrMcycleh); // reads high word at cycle 4 (0)
        p.csrr(4, kCsrMcycle); // reads 5
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(100u), 7u, "mcycle-write program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "mcycle-write program halts cleanly");
        checkRegs(f.cpu, { { 2, 2u }, { 3, 0u }, { 4, 5u } }, "mcycle writes are ignored");
    }
}

void testCsrReadWrite()
{
    // CSRRW/CSRRS/CSRRC and immediate variants on mstatus.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 0x123);
        p.csrrw(2, kCsrMstatus, 1); // x2 = 0, mstatus = 0x123
        p.csrrs(3, kCsrMstatus, 0); // x3 = 0x123, no write (rs1 = x0)
        p.addi(4, 0, 0x00F);
        p.csrrs(5, kCsrMstatus, 4); // x5 = 0x123, mstatus = 0x12F
        p.csrrc(6, kCsrMstatus, 4); // x6 = 0x12F, mstatus = 0x120
        p.csrrwi(7, kCsrMstatus, 5); // x7 = 0x120, mstatus = 5
        p.csrrsi(8, kCsrMstatus, 2); // x8 = 5, mstatus = 7
        p.csrrci(9, kCsrMstatus, 1); // x9 = 7, mstatus = 6
        p.csrr(10, kCsrMstatus); // x10 = 6
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 11u, "CSR read/write program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "CSR read/write program halts cleanly");
        checkRegs(f.cpu,
                  { { 2, 0u },
                    { 3, 0x123u },
                    { 5, 0x123u },
                    { 6, 0x12Fu },
                    { 7, 0x120u },
                    { 8, 5u },
                    { 9, 7u },
                    { 10, 6u } },
                  "mstatus CSR operations");
    }

    // Immediate forms with zimm = 0 do not write; CSRRW with rd = x0 still writes.
    {
        Fixture f;
        Program p;
        p.csrrwi(1, kCsrMstatus, 0x1F); // x1 = 0, mstatus = 0x1F
        p.csrrsi(0, kCsrMstatus, 0); // zimm 0: no write
        p.csrrci(0, kCsrMstatus, 0); // zimm 0: no write
        p.csrr(2, kCsrMstatus); // x2 = 0x1F
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 5u, "CSR zimm-zero program cycles");
        checkRegs(f.cpu, { { 0, 0u }, { 1, 0u }, { 2, 0x1Fu } }, "CSR zimm-zero semantics");
    }

    // mtvec round trip; rd = x0 on CSRRW writes and discards; CSRRS with a
    // non-zero register holding zero still performs a (no-op) write.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 0x456);
        p.csrrw(0, kCsrMtvec, 1); // mtvec = 0x456, x0 stays 0
        p.csrr(2, kCsrMtvec); // x2 = 0x456
        p.addi(3, 0, 0);
        p.csrrs(0, kCsrMtvec, 3); // rs1 != 0: writes old | 0
        p.csrr(4, kCsrMtvec); // x4 = 0x456
        p.csrrw(5, kCsrMtvec, 0); // x5 = 0x456, mtvec = 0
        p.csrr(6, kCsrMtvec); // x6 = 0
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 9u, "CSR mtvec program cycles");
        checkRegs(f.cpu, { { 0, 0u }, { 2, 0x456u }, { 4, 0x456u }, { 5, 0x456u }, { 6, 0u } }, "mtvec operations");
    }

    // mepc/mcause/mtval are harmless storage; misa and mhartid are read-only.
    {
        Fixture f;
        Program p;
        p.loadImm(1, 0x12345678u);
        p.csrw(kCsrMepc, 1);
        p.csrr(2, kCsrMepc);
        p.csrw(kCsrMcause, 1);
        p.csrr(3, kCsrMcause);
        p.csrw(kCsrMtval, 1);
        p.csrr(4, kCsrMtval);
        p.csrr(5, kCsrMhartid); // 0
        p.csrr(6, kCsrMisa); // RV32IM: MXL=1, I, M
        p.csrw(kCsrMhartid, 1);
        p.csrr(7, kCsrMhartid); // writes ignored -> 0
        p.csrw(kCsrMisa, 1);
        p.csrr(8, kCsrMisa); // writes ignored -> 0x40001100
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 15u, "CSR storage program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "CSR storage program halts cleanly");
        checkRegs(f.cpu,
                  { { 2, 0x12345678u },
                    { 3, 0x12345678u },
                    { 4, 0x12345678u },
                    { 5, 0u },
                    { 6, 0x40001100u },
                    { 7, 0u },
                    { 8, 0x40001100u } },
                  "mepc/mcause/mtval/misa/mhartid");
    }

    // Unknown CSRs read as zero, ignore writes, and never fault.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 0x77);
        p.csrw(0x7C0u, 1);
        p.csrr(2, 0x7C0u);
        p.csrr(3, 0x123u);
        p.csrrs(4, 0xBC0u, 0);
        p.csrw(0xFFFu, 1);
        p.csrr(5, 0xFFFu);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 8u, "unknown CSR program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "unknown CSRs do not fault");
        checkRegs(f.cpu, { { 2, 0u }, { 3, 0u }, { 4, 0u }, { 5, 0u } }, "unknown CSR reads return 0");
    }
}

void testFaults()
{
    // ECALL faults cleanly with a message and leaves the PC at the ECALL.
    {
        Fixture f;
        Program p;
        p.ecall();
        p.addi(1, 0, 1);
        p.wfi();
        f.load(p);

        const uint64_t used = f.cpu.run(10u);
        checkU64(used, 1u, "ECALL counts 1 cycle");
        check(f.cpu.faulted() && !f.cpu.halted(), "ECALL faults");
        checkContains(f.cpu.faultMessage(), "ECALL", "ECALL message");
        checkContains(f.cpu.faultMessage(), "0x08000000", "ECALL message includes pc");
        checkU32(f.cpu.pc(), kFlashBase, "pc stays at ECALL");
        checkU64(f.cpu.cycles(), 1u, "cycles after ECALL");
        checkReg(f.cpu, 1, 0u, "instruction after ECALL did not run");
        checkU64(f.cpu.run(10u), 0u, "run after ECALL returns 0");
        checkU64(f.cpu.cycles(), 1u, "cycles unchanged after faulted run");

        f.cpu.reset(f.bus);
        check(!f.cpu.faulted(), "reset clears faulted");
        check(f.cpu.faultMessage().isEmpty(), "reset clears faultMessage");
        checkU64(f.cpu.cycles(), 0u, "reset clears cycles after fault");
    }

    // EBREAK faults with a message and leaves the PC at the EBREAK.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 1);
        p.ebreak();
        p.addi(2, 0, 2);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1u), 1u, "instruction before EBREAK");
        checkReg(f.cpu, 1, 1u, "instruction before EBREAK ran");
        const uint64_t used = f.cpu.run(10u);
        checkU64(used, 1u, "EBREAK counts 1 cycle");
        check(f.cpu.faulted(), "EBREAK faults");
        checkContains(f.cpu.faultMessage(), "EBREAK", "EBREAK message");
        checkContains(f.cpu.faultMessage(), "0x08000004", "EBREAK message includes pc");
        checkU32(f.cpu.pc(), kFlashBase + 4u, "pc stays at EBREAK");
        checkReg(f.cpu, 2, 0u, "instruction after EBREAK did not run");
    }

    // Illegal instruction encodings.
    struct IllegalCase {
        uint32_t word;
        const char* label;
    };
    const IllegalCase cases[] = {
        { 0xFFFFFFFFu, "all ones / unknown opcode 0x7F" },
        { 0x00000000u, "zero word / 16-bit compressed encoding" },
        { 0x00003003u, "LOAD funct3 = 3" },
        { 0x00001067u, "JALR funct3 = 1" },
        { 0x00002063u, "BRANCH funct3 = 2" },
        { 0x00003023u, "STORE funct3 = 3" },
        { encodeR(0x02u, 0, 0, 0u, 0, 0x33u), "OP funct7 = 0x02" },
        { encodeR(0x20u, 0, 0, 1u, 0, 0x33u), "OP funct7 = 0x20 funct3 = 1" },
        { encodeI(0x020, 0, 1u, 0, 0x13u), "SLLI funct7 = 1" },
        { encodeI(0x201, 0, 5u, 0, 0x13u), "SRLI/SRAI funct7 = 0x10" },
        { 0x0000200Fu, "MISC-MEM funct3 = 2" },
        { 0x30004073u, "SYSTEM CSR funct3 = 4" },
        { 0x30200073u, "MRET (traps are not modeled)" },
        { 0x0000000Bu, "custom-0 opcode" },
    };
    for (const IllegalCase& item : cases) {
        Fixture f;
        Program p;
        p.raw(item.word);
        p.addi(1, 0, 1);
        f.load(p);

        const uint64_t used = f.cpu.run(10u);
        const std::string label = std::string("illegal instruction (") + item.label + ")";
        checkU64(used, 1u, label + " counts 1 cycle");
        check(f.cpu.faulted() && !f.cpu.halted(), label + " faults");
        checkContains(f.cpu.faultMessage(), "Illegal instruction", label + " message");
        checkContains(f.cpu.faultMessage(), "0x08000000", label + " message includes pc");
        checkU32(f.cpu.pc(), kFlashBase, label + " keeps pc at faulting instruction");
        checkReg(f.cpu, 1, 0u, label + " does not execute the next instruction");
        checkU64(f.cpu.run(10u), 0u, label + " is idempotent");
    }
}

void testHaltAndFetchFaults()
{
    // WFI halts cleanly and advances the PC past the WFI.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 7);
        p.wfi();
        p.addi(2, 0, 9);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 2u, "WFI program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "WFI halts cleanly");
        checkU32(f.cpu.pc(), kFlashBase + 8u, "pc advances past WFI");
        checkRegs(f.cpu, { { 1, 7u }, { 2, 0u } }, "WFI program registers");
        checkU64(f.cpu.run(100u), 0u, "run after WFI returns 0");
        checkU64(f.cpu.cycles(), 2u, "cycles unchanged after halted run");

        f.cpu.reset(f.bus);
        check(!f.cpu.halted() && !f.cpu.faulted(), "reset clears halted");
        checkU32(f.cpu.pc(), kFlashBase, "reset after WFI restores pc");
    }

    // A misaligned reset vector faults on the first fetch without consuming cycles.
    {
        Fixture f;
        f.bus.setBootAddress(kFlashBase + 2u);
        f.cpu.reset(f.bus);
        check(!f.cpu.faulted(), "reset does not fault for an executable but misaligned address");
        checkU32(f.cpu.pc(), kFlashBase + 2u, "pc set to misaligned boot address");

        checkU64(f.cpu.run(10u), 0u, "misaligned fetch consumes no cycles");
        check(f.cpu.faulted() && !f.cpu.halted(), "misaligned boot address faults");
        checkContains(f.cpu.faultMessage(), "Misaligned instruction fetch", "misaligned fetch message");
        checkU32(f.cpu.pc(), kFlashBase + 2u, "pc stays at misaligned boot address");
        checkU64(f.cpu.run(10u), 0u, "misaligned fetch fault is idempotent");
    }

    // A reset vector in non-executable memory is reported at reset time.
    {
        Fixture f;
        f.bus.setBootAddress(0x30000000u);
        f.cpu.reset(f.bus);
        check(f.cpu.faulted() && !f.cpu.halted(), "reset faults for an unmapped boot address");
        checkContains(f.cpu.faultMessage(), "instruction fetch from unmapped address 0x30000000",
                      "unmapped reset vector message");
        checkU32(f.cpu.pc(), 0x30000000u, "pc set to unmapped boot address");
        checkU64(f.cpu.cycles(), 0u, "no cycles consumed by an unmapped reset vector");
        checkU64(f.cpu.run(10u), 0u, "run on unmapped reset vector returns 0");
        checkU64(f.cpu.cycles(), 0u, "cycles still 0 after unmapped reset vector");
    }
}

void testBusErrorsDoNotThrow()
{
    // Exception thrown by a bus read while fetching.
    {
        ThrowingBus bus;
        RiscvCpu cpu;
        cpu.reset(bus);
        check(!cpu.faulted(), "throwing bus: reset does not fault");

        uint64_t used = 0;
        bool escaped = false;
        try {
            used = cpu.run(10u);
        } catch (...) {
            escaped = true;
        }
        check(!escaped, "bus read exception does not escape run()");
        checkU64(used, 0u, "throwing read: no cycles counted");
        check(cpu.faulted() && !cpu.halted(), "throwing read: core is faulted");
        checkContains(cpu.faultMessage(), "Bus error", "throwing read: fault message");
        checkContains(cpu.faultMessage(), "synthetic bus read failure", "throwing read: original error text");
        checkU32(cpu.pc(), kFlashBase, "throwing read: pc stays at faulting address");
        checkU64(cpu.run(10u), 0u, "throwing read: run after fault returns 0");
    }

    // Exception thrown by a bus write during a store instruction.
    {
        ThrowingBus bus;
        bus.throwOnWrite = true;
        RiscvCpu cpu;
        cpu.reset(bus);

        uint64_t used = 0;
        bool escaped = false;
        try {
            used = cpu.run(10u);
        } catch (...) {
            escaped = true;
        }
        check(!escaped, "bus write exception does not escape run()");
        checkU64(used, 0u, "throwing write: no cycles counted");
        check(cpu.faulted() && !cpu.halted(), "throwing write: core is faulted");
        checkContains(cpu.faultMessage(), "Bus error", "throwing write: fault message");
        checkContains(cpu.faultMessage(), "synthetic bus write failure", "throwing write: original error text");
        checkU32(cpu.pc(), kFlashBase, "throwing write: pc stays at faulting instruction");
    }
}

void testRunningPrograms()
{
    // Sum 1..10 with a backward branch, store to SRAM, read back, sample mcycle.
    const uint32_t sumCycles = 48u;
    for (int run = 0; run < 2; ++run) {
        Fixture f;
        Program p;
        p.addi(1, 0, 10); // counter
        p.addi(2, 0, 0); // sum
        p.add(2, 2, 1); // loop @ 0x08
        p.addi(1, 1, -1);
        p.bne(1, 0, -8); // -> 0x08
        p.lui(3, kSramBase);
        p.sw(2, 3, 0);
        p.lw(4, 3, 0);
        p.csrr(5, kCsrMcycle);
        p.wfi();
        f.load(p);

        // Step with a small budget first: 5 cycles covers addi, addi, add,
        // addi and the taken branch (cost 2), overshooting to 6 cycles.
        if (run == 0) {
            const uint64_t first = f.cpu.run(5u);
            checkU64(first, 6u, "sum loop first budget overshoots to 6 cycles");
            checkU32(f.cpu.pc(), kFlashBase + 8u, "sum loop pc after taken branch");
            checkRegs(f.cpu, { { 1, 9u }, { 2, 10u } }, "sum loop state after first budget");
            check(!f.cpu.faulted() && !f.cpu.halted(), "sum loop still running after first budget");
        }

        const uint64_t rest = f.cpu.run(1000u);
        if (run == 0) {
            checkU64(rest, sumCycles - 6u, "sum loop remaining cycles");
        } else {
            checkU64(rest, sumCycles, "sum loop total cycles");
        }
        check(f.cpu.halted() && !f.cpu.faulted(), "sum loop halts cleanly");
        checkU64(f.cpu.cycles(), sumCycles, "sum loop total cycles");
        checkRegs(f.cpu, { { 1, 0u }, { 2, 55u }, { 4, 55u }, { 5, 46u } }, "sum loop final state");
        checkU32(f.bus.peek32(kSramBase), 55u, "sum loop stored 55 to SRAM");
        // mcycle was read at cycle 46 (start of the CSR instruction); the read
        // itself and the WFI bring the total to 48.
        checkU32(f.cpu.pc(), kFlashBase + 0x28u, "sum loop pc after WFI");
    }

    // Fibonacci(10) = 55 with a counted loop.
    {
        Fixture f;
        Program p;
        p.addi(1, 0, 0); // a = F(0)
        p.addi(2, 0, 1); // b = F(1)
        p.addi(3, 0, 10); // n
        p.add(4, 1, 2); // loop @ 0x0C: c = a + b
        p.addi(1, 2, 0); // a = b
        p.addi(2, 4, 0); // b = c
        p.addi(3, 3, -1);
        p.bne(3, 0, -16); // -> 0x0C
        p.lui(5, kSramBase);
        p.sw(1, 5, 0);
        p.lw(6, 5, 0);
        p.csrr(7, kCsrMcycle);
        p.wfi();
        f.load(p);

        checkU64(f.cpu.run(1000u), 69u, "Fibonacci program cycles");
        check(f.cpu.halted() && !f.cpu.faulted(), "Fibonacci program halts cleanly");
        checkRegs(f.cpu,
                  { { 1, 55u }, { 2, 89u }, { 3, 0u }, { 4, 89u }, { 6, 55u }, { 7, 67u } },
                  "Fibonacci program registers");
        checkU32(f.bus.peek32(kSramBase), 55u, "Fibonacci result in SRAM");
        checkU32(f.cpu.pc(), kFlashBase + 0x34u, "Fibonacci pc after WFI");
    }

    // Deterministic cycle counts across two independent runs.
    {
        Program p;
        p.addi(1, 0, 4);
        p.addi(2, 0, 0);
        p.add(2, 2, 1);
        p.addi(1, 1, -1);
        p.bne(1, 0, -8);
        p.wfi();

        Fixture a;
        Fixture b;
        a.load(p);
        b.load(p);
        const uint64_t cyclesA = a.cpu.run(1000u);
        const uint64_t cyclesB = b.cpu.run(1000u);
        checkU64(cyclesA, cyclesB, "independent runs produce identical cycle counts");
        checkU64(cyclesA, 2u + 4u * 2u + (3u * 2u + 1u) + 1u, "loop cycle formula");
        checkReg(a.cpu, 2, 10u, "first run result");
        checkReg(b.cpu, 2, 10u, "second run result");
    }
}

// ---------------------------------------------------------------------------
// GD32VF103 demo validation
// ---------------------------------------------------------------------------

constexpr uint32_t kGpioBase[3] = { 0x40010800u, 0x40010C00u, 0x40011000u };
constexpr uint32_t kUsart0Base = 0x40013800u;
constexpr uint32_t kCoreClockHz = 108000000u;
constexpr uint32_t kCyclesPerMs = kCoreClockHz / 1000u;

struct PinTransition {
    uint64_t cycle = 0;
    bool on = false;
};

// Models the parts of the GD32VF103 machine layer that the blinky firmware
// touches: flash (128 KiB at 0x08000000), SRAM (32 KiB at 0x20000000), the
// GPIOA/B/C register blocks, USART0, and an ignored RCU APB2EN register.
//
// Register behaviour mirrors the machine layer:
//   GPIO  CTL0/CTL1 (reset 0x88888888), ISTAT, OCTL, BOP, BC; 4 bits per pin
//         (MODE[1:0] + CTL[1:0]); output pins follow OCTL, input pins read the
//         pull-up/pull-down level; PA0 is pulled to ground while the button is
//         pressed.
//   USART STAT = TBE | TC | (RBNE when RX data is queued), DATA write -> TX,
//         DATA read -> RX, CTL0 stored/read back, BAUD/CTL1 read as zero.
//   RCU   writes ignored, reads zero.
class Gd32MockBus final : public Bus {
public:
    Gd32MockBus()
        : flash_(kFlashSize, 0u)
        , sram_(kSramSize, 0u)
    {
        resetPeripherals();
    }

    uint32_t bootAddress() const override { return kFlashBase; }

    bool isExecutable(uint32_t address) const override { return inFlash(address) || inSram(address); }

    // Button schedule: pressed while buttonPressCycle <= cycles < buttonReleaseCycle.
    uint64_t buttonPressCycle = std::numeric_limits<uint64_t>::max();
    uint64_t buttonReleaseCycle = std::numeric_limits<uint64_t>::max();

    bool buttonPressedAt(uint64_t cycles) const
    {
        return cycles >= buttonPressCycle && cycles < buttonReleaseCycle;
    }

    // ---- Bus interface ---------------------------------------------------
    uint8_t read8(uint32_t address, uint64_t cycles) override
    {
        if (inFlash(address)) {
            return flash_[address - kFlashBase];
        }
        if (inSram(address)) {
            return sram_[address - kSramBase];
        }
        const uint32_t word = readPeripheral32(address & ~3u, cycles);
        return static_cast<uint8_t>((word >> (8u * (address & 3u))) & 0xFFu);
    }

    uint16_t read16(uint32_t address, uint64_t cycles) override
    {
        if (inFlash(address) && inFlash(address + 1u)) {
            return loadHalf(flash_, address - kFlashBase);
        }
        if (inSram(address) && inSram(address + 1u)) {
            return loadHalf(sram_, address - kSramBase);
        }
        return static_cast<uint16_t>(read8(address, cycles) | (static_cast<uint16_t>(read8(address + 1u, cycles)) << 8));
    }

    uint32_t read32(uint32_t address, uint64_t cycles) override
    {
        if (inFlash(address) && inFlash(address + 3u)) {
            return loadWord(flash_, address - kFlashBase);
        }
        if (inSram(address) && inSram(address + 3u)) {
            return loadWord(sram_, address - kSramBase);
        }
        if ((address & 3u) == 0u) {
            return readPeripheral32(address, cycles);
        }
        return static_cast<uint32_t>(read8(address, cycles)) | (static_cast<uint32_t>(read8(address + 1u, cycles)) << 8)
            | (static_cast<uint32_t>(read8(address + 2u, cycles)) << 16)
            | (static_cast<uint32_t>(read8(address + 3u, cycles)) << 24);
    }

    void write8(uint32_t address, uint8_t value, uint64_t cycles) override
    {
        if (inSram(address)) {
            sram_[address - kSramBase] = value;
            return;
        }
        if (inFlash(address)) {
            return; // flash is read-only for the CPU
        }
        // The demo performs aligned 32-bit MMIO stores only; sub-word
        // peripheral writes are ignored by this mock.
        (void)cycles;
    }

    void write16(uint32_t address, uint16_t value, uint64_t cycles) override
    {
        if (inSram(address) && inSram(address + 1u)) {
            sram_[address - kSramBase] = static_cast<uint8_t>(value & 0xFFu);
            sram_[address + 1u - kSramBase] = static_cast<uint8_t>(value >> 8);
            return;
        }
        if (inFlash(address) && inFlash(address + 1u)) {
            return;
        }
        (void)cycles;
    }

    void write32(uint32_t address, uint32_t value, uint64_t cycles) override
    {
        if (inSram(address) && inSram(address + 3u) && (address & 3u) == 0u) {
            storeWord(sram_, address - kSramBase, value);
            return;
        }
        if ((address & 3u) == 0u) {
            if (inFlash(address)) {
                return; // flash is read-only for the CPU
            }
            writePeripheral32(address, value, cycles);
            return;
        }
        for (uint32_t i = 0; i < 4u; ++i) {
            write8(address + i, static_cast<uint8_t>((value >> (8u * i)) & 0xFFu), cycles);
        }
    }

    uint16_t readProgram16(uint32_t byteAddress) override { return read16(byteAddress, 0u); }
    uint8_t readProgram8(uint32_t byteAddress) override { return read8(byteAddress, 0u); }

    // ---- Test helpers ----------------------------------------------------
    bool flashPoke(uint32_t address, uint8_t value)
    {
        if (!inFlash(address)) {
            return false;
        }
        flash_[address - kFlashBase] = value;
        return true;
    }

    void pushRx(uint8_t byte) { rxQueue_.push_back(byte); }

    const std::string& uartText() const { return uartTx_; }
    const std::vector<PinTransition>& ledTransitions() const { return ledTransitions_; }
    const std::vector<PinTransition>& buzzerTransitions() const { return buzzerTransitions_; }
    bool ledOn() const { return ledOn_; }
    bool buzzerOn() const { return buzzerOn_; }

private:
    struct GpioState {
        uint32_t ctl0 = 0x88888888u; // GD32 reset value: pull-up/down input
        uint32_t ctl1 = 0x88888888u;
        uint32_t octl = 0u;
    };

    void resetPeripherals()
    {
        for (GpioState& state : gpio_) {
            state = GpioState{};
        }
        usartCtl0_ = 0u;
        uartTx_.clear();
        rxQueue_.clear();
        ledTransitions_.clear();
        buzzerTransitions_.clear();
        ledOn_ = false;
        buzzerOn_ = false;
    }

    static bool inFlash(uint32_t address) { return address >= kFlashBase && (address - kFlashBase) < kFlashSize; }
    static bool inSram(uint32_t address) { return address >= kSramBase && (address - kSramBase) < kSramSize; }

    static uint16_t loadHalf(const std::vector<uint8_t>& memory, uint32_t offset)
    {
        return static_cast<uint16_t>(memory[offset] | (static_cast<uint16_t>(memory[offset + 1u]) << 8));
    }

    static uint32_t loadWord(const std::vector<uint8_t>& memory, uint32_t offset)
    {
        return static_cast<uint32_t>(memory[offset]) | (static_cast<uint32_t>(memory[offset + 1u]) << 8)
            | (static_cast<uint32_t>(memory[offset + 2u]) << 16) | (static_cast<uint32_t>(memory[offset + 3u]) << 24);
    }

    static void storeWord(std::vector<uint8_t>& memory, uint32_t offset, uint32_t value)
    {
        for (uint32_t i = 0; i < 4u; ++i) {
            memory[offset + i] = static_cast<uint8_t>((value >> (8u * i)) & 0xFFu);
        }
    }

    uint32_t inputStatus(uint32_t port, uint64_t cycles) const
    {
        const GpioState& state = gpio_[port];
        uint32_t bits = 0;
        for (uint32_t pin = 0; pin < 16u; ++pin) {
            const uint32_t nibble = ((pin < 8u ? state.ctl0 : state.ctl1) >> (4u * (pin & 7u))) & 0xFu;
            const uint32_t mode = nibble & 0x3u;
            const uint32_t ctl = (nibble >> 2) & 0x3u;
            bool level = false;
            if (mode == 0u) {
                // Input: internal pull-up reads high; pull-down and floating read low.
                level = (ctl == 2u) && (((state.octl >> pin) & 1u) != 0u);
                if (port == 0u && pin == 0u && buttonPressedAt(cycles)) {
                    level = false; // button pulls PA0 to ground
                }
            } else {
                // Output: pin level follows OCTL (push-pull and open-drain high).
                level = ((state.octl >> pin) & 1u) != 0u;
            }
            if (level) {
                bits |= (1u << pin);
            }
        }
        return bits;
    }

    uint32_t readGpio(uint32_t port, uint32_t offset, uint64_t cycles) const
    {
        const GpioState& state = gpio_[port];
        switch (offset) {
        case 0x00u:
            return state.ctl0;
        case 0x04u:
            return state.ctl1;
        case 0x08u:
            return inputStatus(port, cycles);
        case 0x0Cu:
            return state.octl;
        default:
            return 0u;
        }
    }

    void recordTransitions(uint64_t cycles)
    {
        const bool led = ((gpio_[0].octl >> 5) & 1u) != 0u;
        if (led != ledOn_) {
            ledOn_ = led;
            ledTransitions_.push_back({ cycles, led });
        }
        const bool buzzer = ((gpio_[1].octl >> 8) & 1u) != 0u;
        if (buzzer != buzzerOn_) {
            buzzerOn_ = buzzer;
            buzzerTransitions_.push_back({ cycles, buzzer });
        }
    }

    void writeGpio(uint32_t port, uint32_t offset, uint32_t value, uint64_t cycles)
    {
        GpioState& state = gpio_[port];
        switch (offset) {
        case 0x00u:
            state.ctl0 = value;
            break;
        case 0x04u:
            state.ctl1 = value;
            break;
        case 0x08u:
            return; // ISTAT is read-only
        case 0x0Cu:
            state.octl = value & 0xFFFFu;
            break;
        case 0x10u:
            state.octl = (state.octl | (value & 0xFFFFu)) & 0xFFFFu;
            break;
        case 0x14u:
            state.octl &= ~(value & 0xFFFFu);
            break;
        default:
            return;
        }
        recordTransitions(cycles);
    }

    uint32_t readPeripheral32(uint32_t address, uint64_t cycles)
    {
        for (uint32_t port = 0; port < 3u; ++port) {
            if (address >= kGpioBase[port] && address < kGpioBase[port] + 0x400u) {
                return readGpio(port, address - kGpioBase[port], cycles);
            }
        }
        if (address >= kUsart0Base && address < kUsart0Base + 0x400u) {
            switch (address - kUsart0Base) {
            case 0x00u: // STAT: TBE | TC | RBNE
                return 0xC0u | (rxQueue_.empty() ? 0u : 0x20u);
            case 0x04u: { // DATA: pop one received byte
                if (rxQueue_.empty()) {
                    return 0u;
                }
                const uint8_t byte = rxQueue_.front();
                rxQueue_.erase(rxQueue_.begin());
                return byte;
            }
            case 0x0Cu:
                return usartCtl0_;
            default:
                return 0u;
            }
        }
        return 0u; // RCU and unmapped reads
    }

    void writePeripheral32(uint32_t address, uint32_t value, uint64_t cycles)
    {
        for (uint32_t port = 0; port < 3u; ++port) {
            if (address >= kGpioBase[port] && address < kGpioBase[port] + 0x400u) {
                writeGpio(port, address - kGpioBase[port], value, cycles);
                return;
            }
        }
        if (address >= kUsart0Base && address < kUsart0Base + 0x400u) {
            const uint32_t offset = address - kUsart0Base;
            if (offset == 0x04u) {
                const uint8_t byte = static_cast<uint8_t>(value & 0xFFu);
                if (byte != 0u) {
                    uartTx_.push_back(static_cast<char>(byte)); // machine drops NUL bytes
                }
            } else if (offset == 0x0Cu) {
                usartCtl0_ = value;
            }
            return;
        }
        // RCU and unknown writes are ignored.
    }

    GpioState gpio_[3];
    uint32_t usartCtl0_ = 0u;
    std::string uartTx_;
    std::vector<uint8_t> rxQueue_;
    std::vector<PinTransition> ledTransitions_;
    std::vector<PinTransition> buzzerTransitions_;
    bool ledOn_ = false;
    bool buzzerOn_ = false;
    std::vector<uint8_t> flash_;
    std::vector<uint8_t> sram_;
};

struct HexImageInfo {
    uint32_t bytes = 0;
    uint32_t minAddress = std::numeric_limits<uint32_t>::max();
    uint32_t maxAddress = 0;
};

int hexNibble(char c)
{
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
}

bool loadIntelHex(const std::string& path, Gd32MockBus& bus, HexImageInfo& info, std::string& error)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open firmware file: " + path;
        return false;
    }

    uint32_t upper = 0;
    bool sawEof = false;
    bool sawData = false;
    int lineNumber = 0;
    std::string line;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::string where = "line " + std::to_string(lineNumber);
        if (line[0] != ':') {
            error = "invalid Intel HEX record at " + where;
            return false;
        }
        if (line.size() < 11u || ((line.size() - 1u) % 2u) != 0u) {
            error = "truncated Intel HEX record at " + where;
            return false;
        }

        std::vector<uint8_t> record;
        record.reserve((line.size() - 1u) / 2u);
        for (std::size_t i = 1; i < line.size(); i += 2) {
            const int high = hexNibble(line[i]);
            const int low = hexNibble(line[i + 1]);
            if (high < 0 || low < 0) {
                error = "invalid hex digit at " + where;
                return false;
            }
            record.push_back(static_cast<uint8_t>((high << 4) | low));
        }

        const uint32_t count = record[0];
        if (record.size() != count + 5u) {
            error = "record length mismatch at " + where;
            return false;
        }
        uint8_t sum = 0;
        for (uint8_t byte : record) {
            sum = static_cast<uint8_t>(sum + byte);
        }
        if (sum != 0u) {
            error = "checksum mismatch at " + where;
            return false;
        }

        const uint32_t address = (static_cast<uint32_t>(record[1]) << 8) | record[2];
        const uint8_t type = record[3];
        switch (type) {
        case 0x00u: // data
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t target = upper + address + i;
                if (!bus.flashPoke(target, record[4u + i])) {
                    error = "data byte outside flash at " + hex32(target) + " (" + where + ")";
                    return false;
                }
                ++info.bytes;
                info.minAddress = std::min(info.minAddress, target);
                info.maxAddress = std::max(info.maxAddress, target);
                sawData = true;
            }
            break;
        case 0x01u: // end of file
            sawEof = true;
            break;
        case 0x02u: // extended segment address
            if (count != 2u) {
                error = "bad extended segment address record at " + where;
                return false;
            }
            upper = ((static_cast<uint32_t>(record[4]) << 8) | record[5]) << 4;
            break;
        case 0x03u: // start segment address: ignored, boot is fixed
            break;
        case 0x04u: // extended linear address
            if (count != 2u) {
                error = "bad extended linear address record at " + where;
                return false;
            }
            upper = ((static_cast<uint32_t>(record[4]) << 8) | record[5]) << 16;
            break;
        case 0x05u: // start linear address: ignored, boot is fixed
            break;
        default:
            error = "unsupported Intel HEX record type " + std::to_string(type) + " at " + where;
            return false;
        }
        if (sawEof) {
            break;
        }
    }

    if (!sawEof) {
        error = "missing Intel HEX end-of-file record";
        return false;
    }
    if (!sawData) {
        error = "Intel HEX file contains no data records";
        return false;
    }
    return true;
}

int countOccurrences(const std::string& text, const std::string& needle)
{
    if (needle.empty()) {
        return 0;
    }
    int count = 0;
    std::size_t position = 0;
    while ((position = text.find(needle, position)) != std::string::npos) {
        ++count;
        position += needle.size();
    }
    return count;
}

std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
        start = end + 1u;
    }
    return lines;
}

bool parseTimestampMs(const std::string& line, uint32_t& result)
{
    if (line.empty() || line[0] != '[') {
        return false;
    }
    const std::size_t marker = line.find(" ms]");
    if (marker == std::string::npos || marker <= 1u) {
        return false;
    }
    std::string digits = line.substr(1u, marker - 1u);
    const std::size_t first = digits.find_first_not_of(' ');
    if (first == std::string::npos) {
        return false;
    }
    const std::size_t last = digits.find_last_not_of(' ');
    digits = digits.substr(first, last - first + 1u);
    char* end = nullptr;
    const unsigned long value = std::strtoul(digits.c_str(), &end, 10);
    if (end == digits.c_str() || *end != '\0') {
        return false;
    }
    result = static_cast<uint32_t>(value);
    return true;
}

bool levelAt(const std::vector<PinTransition>& transitions, uint64_t cycle)
{
    bool level = false;
    for (const PinTransition& transition : transitions) {
        if (transition.cycle > cycle) {
            break;
        }
        level = transition.on;
    }
    return level;
}

void runGd32DemoValidation(const std::string& hexPath)
{
    Gd32MockBus bus;
    HexImageInfo image;
    std::string error;
    if (!loadIntelHex(hexPath, bus, image, error)) {
        fail("demo firmware: " + error);
        return;
    }

    std::printf("  firmware: %s\n", hexPath.c_str());
    std::printf("  flash image: %u bytes at 0x%08x..0x%08x (128 KiB flash)\n", image.bytes, image.minAddress,
                image.maxAddress);
    check(image.bytes > 0u, "demo: firmware image is not empty");
    check(image.minAddress == kFlashBase, "demo: firmware image starts at 0x08000000");
    check(image.maxAddress < kFlashBase + kFlashSize, "demo: firmware image fits in 128 KiB flash");

    // Schedule: button held from 300 ms to 900 ms in simulated time.
    constexpr uint64_t kPressMs = 300u;
    constexpr uint64_t kReleaseMs = 900u;
    constexpr uint64_t kRunEndMs = 1700u;
    const uint64_t pressCycle = kPressMs * kCyclesPerMs;
    const uint64_t releaseCycle = kReleaseMs * kCyclesPerMs;
    const uint64_t endCycle = kRunEndMs * kCyclesPerMs;
    bus.buttonPressCycle = pressCycle;
    bus.buttonReleaseCycle = releaseCycle;

    RiscvCpu cpu;
    cpu.reset(bus);
    check(!cpu.faulted(), "demo: reset does not fault (" + cpu.faultMessage().toStdString() + ")");
    checkU32(cpu.pc(), kFlashBase, "demo: reset pc is the flash base");

    const auto wallStart = std::chrono::steady_clock::now();
    uint64_t runReturned = 0;
    while (cpu.cycles() < endCycle && !cpu.faulted() && !cpu.halted()) {
        const uint64_t remaining = endCycle - cpu.cycles();
        const uint64_t executed = cpu.run(std::min<uint64_t>(2000000u, remaining));
        runReturned += executed;
        if (executed == 0u) {
            break;
        }
    }
    const double wallSeconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
    std::printf("  simulated %.1f ms in %.2f s wall (%llu cycles, %llu returned by run())\n",
                static_cast<double>(cpu.cycles()) / static_cast<double>(kCyclesPerMs), wallSeconds,
                static_cast<unsigned long long>(cpu.cycles()), static_cast<unsigned long long>(runReturned));

    check(!cpu.faulted(), "demo: no CPU fault (" + cpu.faultMessage().toStdString() + ")");
    check(!cpu.halted(), "demo: firmware runs continuously (no WFI)");
    check(cpu.cycles() >= endCycle, "demo: simulation reached the end of the 1700 ms window");
    check(cpu.cycles() < endCycle + 8u, "demo: cycle budget overshoot is at most one instruction");
    checkU64(runReturned, cpu.cycles(), "demo: run() return values sum to cycles()");

    // ---- UART text -------------------------------------------------------
    const std::string uart = bus.uartText();
    check(uart.rfind("GD32VF103 ready @ 108 MHz\r\n", 0) == 0, "demo: UART output starts with the boot banner");
    check(countOccurrences(uart, "heartbeat ") == 4, "demo: exactly four heartbeat lines in 1700 ms");
    check(countOccurrences(uart, "button pressed") == 1, "demo: exactly one button-pressed message");
    check(countOccurrences(uart, "button released") == 1, "demo: exactly one button-released message");

    const std::vector<std::string> lines = splitLines(uart);
    bool sawPressedHeartbeat = false;
    bool sawReleasedHeartbeat = false;
    bool sawPressLine = false;
    bool sawReleaseLine = false;
    uint32_t pressMs = 0;
    uint32_t releaseMs = 0;
    for (const std::string& line : lines) {
        if (line.find("heartbeat ") != std::string::npos) {
            check(line.find("led=") != std::string::npos, "demo: heartbeat has an led field: " + line);
            check(line.find("button=") != std::string::npos, "demo: heartbeat has a button field: " + line);
            check(line.find("buzzer=") != std::string::npos, "demo: heartbeat has a buzzer field: " + line);
            uint32_t timestamp = 0;
            check(parseTimestampMs(line, timestamp), "demo: heartbeat has a timestamp: " + line);
            if (line.find("button=pressed") != std::string::npos) {
                sawPressedHeartbeat = true;
                check(line.find("led=ON") != std::string::npos, "demo: pressed heartbeat reports LED on: " + line);
                check(line.find("buzzer=ON") != std::string::npos,
                      "demo: pressed heartbeat reports buzzer on: " + line);
            }
            if (line.find("button=released") != std::string::npos) {
                sawReleasedHeartbeat = true;
                check(line.find("buzzer=OFF") != std::string::npos,
                      "demo: released heartbeat reports buzzer off: " + line);
            }
        }
        if (line.find("button pressed") != std::string::npos) {
            sawPressLine = true;
            check(parseTimestampMs(line, pressMs), "demo: pressed line has a timestamp: " + line);
            check(line.find("LED held ON") != std::string::npos, "demo: pressed line reports LED held on: " + line);
            check(line.find("buzzer ON") != std::string::npos, "demo: pressed line reports buzzer on: " + line);
        }
        if (line.find("button released") != std::string::npos) {
            sawReleaseLine = true;
            check(parseTimestampMs(line, releaseMs), "demo: released line has a timestamp: " + line);
            check(line.find("LED blinking") != std::string::npos,
                  "demo: released line reports LED blinking: " + line);
            check(line.find("buzzer OFF") != std::string::npos, "demo: released line reports buzzer off: " + line);
        }
    }
    check(sawPressLine, "demo: button-pressed line present");
    check(sawReleaseLine, "demo: button-released line present");
    check(sawPressedHeartbeat, "demo: heartbeat while the button is pressed");
    check(sawReleasedHeartbeat, "demo: heartbeat after the button is released");
    check(pressMs >= 300u && pressMs <= 360u, "demo: press reported after the 20 ms debounce");
    check(releaseMs >= 900u && releaseMs <= 960u, "demo: release reported after the 20 ms debounce");

    // ---- LED and buzzer transitions -------------------------------------
    const std::vector<PinTransition>& led = bus.ledTransitions();
    const std::vector<PinTransition>& buzzer = bus.buzzerTransitions();
    std::printf("  LED transitions:");
    for (const PinTransition& transition : led) {
        std::printf(" %s@%.1fms", transition.on ? "ON" : "OFF",
                    static_cast<double>(transition.cycle) / static_cast<double>(kCyclesPerMs));
    }
    std::printf("\n  buzzer transitions:");
    for (const PinTransition& transition : buzzer) {
        std::printf(" %s@%.1fms", transition.on ? "ON" : "OFF",
                    static_cast<double>(transition.cycle) / static_cast<double>(kCyclesPerMs));
    }
    std::printf("\n");

    check(led.size() == 5u, "demo: LED toggles five times in the 1700 ms window");
    if (led.size() >= 5u) {
        check(led[0].on, "demo: LED first turns on");
        check(led[0].cycle >= 240u * kCyclesPerMs && led[0].cycle <= 260u * kCyclesPerMs,
              "demo: LED turns on at ~250 ms");
        check(!led[1].on, "demo: LED turns off on button release");
        check(led[1].cycle >= releaseCycle && led[1].cycle <= releaseCycle + 40u * kCyclesPerMs,
              "demo: LED off at ~920 ms");
        check(led[2].on, "demo: LED blinks on again after release");
        check(led[2].cycle >= led[1].cycle + 230u * kCyclesPerMs && led[2].cycle <= led[1].cycle + 270u * kCyclesPerMs,
              "demo: first blink half-period after release is ~250 ms");
        check(!led[3].on, "demo: LED turns off again");
        check(led[3].cycle >= led[2].cycle + 230u * kCyclesPerMs && led[3].cycle <= led[2].cycle + 270u * kCyclesPerMs,
              "demo: second blink half-period is ~250 ms");
        check(led[4].on, "demo: LED turns on again");
        check(led[4].cycle >= led[3].cycle + 230u * kCyclesPerMs && led[4].cycle <= led[3].cycle + 270u * kCyclesPerMs,
              "demo: third blink half-period is ~250 ms");
        check(led[4].cycle <= endCycle + 16u, "demo: final LED toggle lies inside the run window");
    }
    for (const PinTransition& transition : led) {
        if (!transition.on) {
            check(!(transition.cycle > pressCycle && transition.cycle < releaseCycle),
                  "demo: LED stays on while the button is held");
        }
    }
    check(levelAt(led, 100u * kCyclesPerMs) == false, "demo: LED is off at 100 ms");
    check(levelAt(led, 600u * kCyclesPerMs), "demo: LED is on at 600 ms while the button is held");
    check(levelAt(led, 1300u * kCyclesPerMs), "demo: LED is on at 1300 ms after blinking resumes");
    check(levelAt(led, 1500u * kCyclesPerMs) == false, "demo: LED is off at 1500 ms");

    check(buzzer.size() == 2u, "demo: buzzer toggles on and off exactly once");
    if (buzzer.size() >= 2u) {
        check(buzzer[0].on, "demo: buzzer turns on for the press");
        check(buzzer[0].cycle >= pressCycle && buzzer[0].cycle <= pressCycle + 40u * kCyclesPerMs,
              "demo: buzzer on at ~320 ms");
        check(!buzzer[1].on, "demo: buzzer turns off for the release");
        check(buzzer[1].cycle >= releaseCycle && buzzer[1].cycle <= releaseCycle + 40u * kCyclesPerMs,
              "demo: buzzer off at ~920 ms");
    }
    check(levelAt(buzzer, 100u * kCyclesPerMs) == false, "demo: buzzer is off before the press");
    check(levelAt(buzzer, 600u * kCyclesPerMs), "demo: buzzer is on at 600 ms while the button is held");
    check(levelAt(buzzer, 1300u * kCyclesPerMs) == false, "demo: buzzer is off after the release");

    // ---- CPU state -------------------------------------------------------
    const QVariantMap state = cpu.debugState();
    const uint32_t sp = state.value(QStringLiteral("x2")).toUInt();
    checkU32(state.value(QStringLiteral("x0")).toUInt(), 0u, "demo: x0 stays 0");
    check(sp >= kSramBase && sp <= kSramBase + kSramSize, "demo: stack pointer is inside SRAM");
    check(cpu.pc() >= kFlashBase && cpu.pc() < kFlashBase + kFlashSize, "demo: pc is inside flash");

    std::printf("  ---- UART output (%zu bytes) ----\n", uart.size());
    for (const std::string& line : lines) {
        std::printf("  | %s\n", line.c_str());
    }
    std::printf("  ---- end UART ----\n");

    // ---- UART receive path: echo and '?' status line --------------------
    const std::size_t beforeRx = bus.uartText().size();
    bus.pushRx('?');
    bus.pushRx('A');
    const uint64_t rxRun = cpu.run(4u * kCyclesPerMs);
    const std::string afterRx = bus.uartText().substr(beforeRx);
    check(rxRun >= 4u * kCyclesPerMs, "demo: RX test ran for at least 4 ms");
    check(!cpu.faulted() && !cpu.halted(), "demo: core still healthy after RX handling");
    check(afterRx.find("status:") != std::string::npos, "demo: '?' prints an immediate status line");
    check(afterRx.find("button=released") != std::string::npos, "demo: status line reports button released");
    check(afterRx.find("heartbeats=4") != std::string::npos, "demo: status line reports four heartbeats");
    check(afterRx.find("led=ON") != std::string::npos, "demo: status line reports LED on");
    check(afterRx.find('A') != std::string::npos, "demo: received character is echoed back");
    std::printf("  RX response:");
    for (const std::string& line : splitLines(afterRx)) {
        std::printf(" %s", line.c_str());
    }
    std::printf("\n");
}

} // namespace

int main(int argc, char** argv)
{
    std::string firmwarePath;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--firmware") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "error: --firmware requires a path to an Intel HEX file\n");
                return 2;
            }
            firmwarePath = argv[++i];
        } else if (argument == "--help" || argument == "-h") {
            std::printf("usage: %s [--firmware <firmware.hex>]\n", argv[0]);
            std::printf("  Runs the RV32I core unit tests. With --firmware, also runs the GD32VF103\n");
            std::printf("  blinky firmware on the core and checks LED, buzzer, button and UART.\n");
            return 0;
        } else {
            std::fprintf(stderr, "error: unknown argument: %s\n", argument.c_str());
            return 2;
        }
    }

    std::printf("RISC-V RV32I core tests\n");
    runTest("identity and reset", testIdentityAndReset);
    runTest("LUI / AUIPC", testLuiAuipc);
    runTest("ALU immediate and shifts", testAluImmediate);
    runTest("ALU register-register", testAluRegister);
    runTest("conditional branches", testBranches);
    runTest("branch loop", testBranchLoop);
    runTest("JAL / JALR and misaligned or unmapped targets", testJumps);
    runTest("loads (all widths, aligned and unaligned)", testLoads);
    runTest("stores (all widths, aligned and unaligned)", testStores);
    runTest("load/store bus access widths and timing", testLoadStoreAccessWidths);
    runTest("RV32M multiply/divide", testMultiplyDivide);
    runTest("FENCE / FENCE.I are NOPs", testFenceAndMiscMem);
    runTest("mcycle / mcycleh reads", testCsrCycleReads);
    runTest("CSR read/write semantics", testCsrReadWrite);
    runTest("ECALL, EBREAK and illegal instructions", testFaults);
    runTest("WFI halt and fetch faults", testHaltAndFetchFaults);
    runTest("bus exceptions never escape run()", testBusErrorsDoNotThrow);
    runTest("running programs and cycle accounting", testRunningPrograms);

    if (!firmwarePath.empty()) {
        std::printf("GD32VF103 demo firmware validation\n");
        runTest("GD32VF103 blinky firmware", [&] { runGd32DemoValidation(firmwarePath); });
    }

    if (g_failures == 0) {
        std::printf("PASS: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("FAIL: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
}
