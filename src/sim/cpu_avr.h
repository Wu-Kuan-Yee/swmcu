// SPDX-License-Identifier: MIT
#pragma once

#include "cpu.h"

#include <array>
#include <cstdint>

namespace swmcu::sim {

// ATmega328P (8-bit AVR) CPU core.
//
// Memory model
// ------------
//   * Program memory (flash): 32 KiB, separate from the data bus. Instructions
//     are fetched through Bus::readProgram16(byteAddress) (little-endian
//     half-words); LPM/ELPM read bytes through Bus::readProgram8(byteAddress).
//   * Data space: R0-R31 at 0x0000-0x001F, I/O at 0x0020-0x005F, extended I/O
//     at 0x0060-0x00FF and SRAM at 0x0100-0x08FF. R0-R31, SREG, SPL/SPH and
//     RAMPZ/EIND are handled inside the core; every other data address is
//     forwarded verbatim to Bus::read8()/write8() (the machine layer decides
//     what is mapped). IN/OUT/SBI/CBI/SBIC/SBIS take I/O addresses 0x00-0x3F
//     and access data address 0x20 + address; LDS/STS and pointer loads/stores
//     use data addresses directly.
//   * The stack pointer starts at 0x08FF and is 12 bits wide (SPL/SPH at data
//     addresses 0x5D/0x5E). Pushes are post-decrementing: the byte is written
//     at SP and SP is then decremented. Return addresses are stored in AVR's
//     big-endian-on-stack order: the low byte is pushed first (higher address),
//     the high byte second (lower address).
//
// Execution model
// ---------------
//   * Reset starts execution at word 0 (byte address 0x0000) with SREG = 0,
//     R0-R31 = 0 and SP = 0x08FF; Bus::bootAddress() is not used for AVR.
//   * pc() and debugState()["pc"] report byte addresses (wordPC * 2).
//   * Cycle counts follow the ATmega328P (AVRe) instruction timing table:
//     one cycle for ALU, bit, branch-not-taken, IN/OUT, LDI/MOV/MOVW, NOP/WDR/
//     SLEEP/BREAK and similar instructions; two for MUL/MULS/MULSU/FMUL*,
//     ADIW/SBIW, LDS/STS, PUSH/POP, LD/ST/LDD/STD, SBI/CBI, RJMP/IJMP/EIJMP,
//     taken BRBS/BRBC and skips of one-word instructions; three for
//     JMP/RCALL/ICALL/LPM/ELPM and skips of two-word instructions; and four for
//     CALL/RET/RETI/EICALL.
//   * XCH/LAS/LAC/LAT are decoded (two cycles, no flags) for completeness even
//     though the ATmega328P does not implement them. ELPM and EIJMP/EICALL use
//     the internal RAMPZ/EIND registers at data addresses 0x5B/0x5C.
//   * No interrupt controller is modelled. The I flag is stored and can be
//     observed or changed (SEI/CLI/RETI/IN/OUT), but no interrupt is ever
//     delivered. WDR is a one-cycle no-op (no watchdog model).
//   * SLEEP and BREAK set halted() and advance PC past the instruction; the
//     remaining cycle budget of the current run() call is consumed so that
//     simulated time still advances while the core is stopped. There is no
//     wake-up source, so a halted core stays halted until reset().
//   * Faults never throw. An illegal or unsupported opcode (DES, SPM), a
//     program-memory read outside flash (LPM/ELPM), a branch/jump/call/return
//     target outside flash, or an instruction fetch at an address rejected by
//     Bus::isExecutable() records a message in faultMessage(), sets faulted(),
//     leaves PC at the faulting instruction (or at the rejected fetch address)
//     and does not charge cycles for the faulting instruction.
//   * Executing past the end of flash (wordPC >= 0x4000) faults rather than
//     wrapping the 14-bit PC, so runaway programs stop with a clear message.
class AvrCpu final : public CpuCore {
public:
    AvrCpu() = default;

    // CpuCore interface.
    QString architecture() const override;
    QString coreName() const override;
    void reset(Bus& bus) override;
    uint64_t run(uint64_t maxCycles) override;
    uint32_t pc() const override;
    uint64_t cycles() const override;
    bool halted() const override;
    bool faulted() const override;
    QString faultMessage() const override;
    QVariantMap debugState() const override;

    // Geometry of the modelled ATmega328P.
    static constexpr uint32_t kFlashBytes = 32u * 1024u;
    static constexpr uint32_t kFlashWords = kFlashBytes / 2u;
    static constexpr uint16_t kRamEnd = 0x08FF;

private:
    // SREG bit masks.
    static constexpr uint8_t kFlagC = 0x01;
    static constexpr uint8_t kFlagZ = 0x02;
    static constexpr uint8_t kFlagN = 0x04;
    static constexpr uint8_t kFlagV = 0x08;
    static constexpr uint8_t kFlagS = 0x10;
    static constexpr uint8_t kFlagH = 0x20;
    static constexpr uint8_t kFlagT = 0x40;
    static constexpr uint8_t kFlagI = 0x80;

    // --- state -----------------------------------------------------------
    std::array<uint8_t, 32> r_{};
    uint16_t sp_ = kRamEnd;
    uint8_t sreg_ = 0;
    uint8_t rampz_ = 0; // RAMPZ at data 0x5B (used by ELPM)
    uint8_t eind_ = 0;  // EIND at data 0x5C (used by EIJMP/EICALL)
    uint32_t pc_ = 0;   // word address
    uint64_t cycles_ = 0;
    bool halted_ = false;
    bool faulted_ = false;
    QString fault_message_;
    Bus* bus_ = nullptr;

    // --- execution -------------------------------------------------------
    void stepOne();
    uint32_t execute(uint16_t op, uint32_t op_word_pc);
    bool fetchWord(uint32_t word_pc, uint16_t& out);
    bool instructionAddressAllowed(uint32_t word_pc) const;
    uint16_t peekWord(uint32_t word_pc) const;
    uint32_t skipNext();
    void fail(const QString& message);
    bool checkTarget(uint32_t word_target, const char* what);
    bool relativeTarget(uint32_t op_word_pc, int32_t offset, uint32_t& target);

    // --- data space ------------------------------------------------------
    uint8_t dataRead8(uint16_t addr);
    void dataWrite8(uint16_t addr, uint8_t value);
    uint8_t reg(int index) const { return r_[static_cast<size_t>(index)]; }
    void setReg(int index, uint8_t value) { r_[static_cast<size_t>(index)] = value; }
    uint16_t regPair(int low) const;
    void setRegPair(int low, uint16_t value);

    // --- stack -----------------------------------------------------------
    void pushByte(uint8_t value);
    uint8_t popByte();
    void pushReturn(uint16_t word_address);
    uint16_t popReturn();

    // --- ALU -------------------------------------------------------------
    bool flag(uint8_t mask) const { return (sreg_ & mask) != 0; }
    void setFlag(uint8_t mask, bool on);
    uint8_t aluAdd(uint8_t d, uint8_t r, bool carry_in);
    uint8_t aluSub(uint8_t d, uint8_t r, bool borrow_in, bool cumulative_z);
    uint8_t aluInc(uint8_t value);
    uint8_t aluDec(uint8_t value);
    uint8_t aluLogic(uint8_t result);
    uint8_t aluShiftRight(uint8_t value, bool arithmetic, bool use_carry);
    void aluMul(uint8_t a, uint8_t b, bool signed_a, bool signed_b, bool fractional);

    // --- helpers ---------------------------------------------------------
    static bool isTwoWordInstruction(uint16_t op);
    static int32_t signExtend(uint32_t value, int bits);
    static uint16_t displacement(uint16_t op);
    static int32_t relativeOffset(uint16_t op, int bits);
    bool readFlashByte(uint32_t byte_address, uint8_t& out);
    uint32_t flashByteAddress(uint16_t z, bool extended) const;
    void setSregBit(int bit, bool on);
};

} // namespace swmcu::sim
