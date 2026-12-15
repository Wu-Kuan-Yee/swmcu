// SPDX-License-Identifier: MIT
#pragma once

#include "cpu.h"

#include <array>
#include <cstdint>

namespace swmcu::sim {

// RV32I interpreter for the GD32VF103 (Longan Nano) target.
//
// Model summary
// -------------
// * Base integer ISA: RV32I, plus the Zicsr extension and the RV32M
//   multiply/divide extension. The C (compressed) extension is not supported:
//   every instruction is 32 bits wide and the PC must be 4-byte aligned.
// * Boot: reset() starts execution at Bus::bootAddress() with x0..x31 zeroed
//   and the cycle counter cleared. There is no vector-table fetch; the first
//   instruction is the 32-bit word at bootAddress(). If the boot address is
//   not executable according to Bus::isExecutable(), reset() records an
//   instruction-fetch fault and run() returns 0.
// * Memory: instructions are fetched with Bus::read32(). Loads and stores use
//   the narrowest naturally aligned bus access; misaligned accesses are
//   supported in hardware-style by composing smaller aligned accesses or
//   individual bytes, so they never trap. The bus `cycles` argument is always
//   the CPU's cycle count at the start of the accessing instruction.
// * Timing: deterministic and intentionally simple. Each instruction costs
//   1 cycle; loads and stores cost 2; taken conditional branches, JAL and JALR
//   cost 2. RV32M instructions also cost 1 cycle. A fetched instruction that
//   raises a fault (illegal instruction, ECALL, EBREAK, misaligned target)
//   costs 1 cycle; a misaligned or non-executable fetch address costs 0
//   cycles. run(maxCycles) checks its budget before each instruction, so it
//   may overshoot by the cost of the last instruction it executes.
// * CSRs: mcycle (0xB00) and mcycleh (0xB80) return the core cycle count as
//   seen at the start of the reading instruction, so a read never includes its
//   own cycle and the 64-bit value never tears. mstatus (0x300), mtvec (0x305),
//   mepc (0x341), mcause (0x342) and mtval (0x343) are plain read/write
//   storage; misa (0x301) reads as RV32IM; mhartid (0xF14) reads as 0.
//   Reads of any other CSR return 0 and writes to cycle, read-only or unknown
//   CSRs are ignored. No traps are taken by the core: mtvec and friends are
//   storage only, and unknown CSR addresses are not faults. A CSR instruction
//   with an invalid encoding (funct3 == 4) faults as an illegal instruction.
// * Traps/faults: ECALL and EBREAK, illegal instructions, misaligned
//   instruction addresses, misaligned control-transfer targets and
//   non-executable fetch addresses stop the core with faulted() == true and a
//   human-readable faultMessage(). The PC is left at the faulting instruction
//   (or at the target of a control transfer that was about to be fetched).
//   WFI halts cleanly (halted() == true) with the PC advanced past the WFI.
//   No exception ever escapes run().
class RiscvCpu final : public CpuCore {
public:
    RiscvCpu() = default;

    // "riscv"
    QString architecture() const override;
    // "RV32I (GD32VF103)"
    QString coreName() const override;

    void reset(Bus& bus) override;
    uint64_t run(uint64_t maxCycles) override;

    uint32_t pc() const override;
    uint64_t cycles() const override;

    bool halted() const override;
    bool faulted() const override;
    QString faultMessage() const override;

    // Keys: x0..x31 (x0 is always 0), pc, cycles. Values are uint32_t, except
    // "cycles", which is a 64-bit unsigned value.
    QVariantMap debugState() const override;

private:
    void step();
    void writeReg(uint32_t index, uint32_t value);
    uint32_t readCsr(uint32_t address) const;
    void writeCsr(uint32_t address, uint32_t value);
    uint16_t readHalf(uint32_t address);
    uint32_t readWord(uint32_t address);
    void writeHalf(uint32_t address, uint16_t value);
    void writeWord(uint32_t address, uint32_t value);

    Bus* bus_ = nullptr;
    std::array<uint32_t, 32> regs_{};
    uint32_t pc_ = 0;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    bool faulted_ = false;
    QString faultMessage_;

    // Machine-mode CSR storage. No trap is ever taken; these only preserve
    // values written by firmware so register dumps stay meaningful.
    uint32_t mstatus_ = 0;
    uint32_t mtvec_ = 0;
    uint32_t mepc_ = 0;
    uint32_t mcause_ = 0;
    uint32_t mtval_ = 0;
};

} // namespace swmcu::sim
