// SPDX-License-Identifier: MIT
#pragma once

#include "cpu.h"

#include <QString>
#include <QVariantMap>
#include <cstdint>

namespace swmcu::sim {

// ARM Cortex-M interpreter: Thumb-1 plus a practical Thumb-2 subset.
//
// The core models the programmer-visible state shared by Cortex-M3 (Thumb-2)
// and Cortex-M0+ (Thumb-1) firmware: r0-r12, SP, LR, PC and the APSR flags
// carried in xPSR. The only difference between the two targets is which
// instructions the compiler emits; the interpreter accepts both subsets and
// does not change behaviour based on the part number.
//
// Reset reads the vector table at Bus::bootAddress(): the first word is the
// initial SP and the second word the reset handler address (bit 0 is forced to
// zero so the core always fetches in Thumb state). LR is set to 0xFFFFFFFF and
// xPSR has only the Thumb bit set.
//
// Exceptions and interrupts are not modelled. SVC, BKPT, UDF, undefined
// encodings, unaligned stack/LDM/STM/LDRD/STRD state and instruction fetches
// from addresses rejected by Bus::isExecutable() finish the run with a human
// readable fault message instead of throwing.
//
// Cycle accounting is deterministic and approximate:
//   * 1 cycle for a 16-bit instruction, 2 cycles for a 32-bit Thumb-2 one.
//   * +1 cycle for every load or store (LDR/STR, LDM/STM, PUSH/POP,
//     LDRD/STRD, including literal loads).
//   * +1 cycle for every taken branch (B, Bcc, BL, BX, BLX, CBZ, CBNZ, and
//     MOV/ADD to PC); 32-bit branches therefore cost 3 cycles when taken.
//   * Instructions skipped by an IT block cost only their fetch cycles.
//   * WFI/WFE halt the core and advance the cycle counter to the end of the
//     current run() budget so that time-dependent peripherals keep moving.
//   * IT, hints, barriers and DMB/DSB/ISB cost their fetch cycles only.
class ArmCpu final : public CpuCore {
public:
    ArmCpu();
    ~ArmCpu() override = default;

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

private:
    enum class StepResult { Ok, Halt, Fault };

    // Register and memory access helpers.
    uint32_t readReg(uint32_t index) const;
    void writeReg(uint32_t index, uint32_t value);
    uint8_t readByte(uint32_t address);
    uint16_t readHalf(uint32_t address);
    uint32_t readWord(uint32_t address);
    void writeByte(uint32_t address, uint8_t value);
    void writeHalf(uint32_t address, uint16_t value);
    void writeWord(uint32_t address, uint32_t value);

    // Execution helpers.
    StepResult step();
    bool execute16(uint16_t hw);
    bool execute32(uint16_t hw1, uint16_t hw2);
    bool executeDataProcessing(uint32_t op, uint32_t rn, uint32_t operand2, uint32_t rd,
                               bool setFlags, uint32_t shifterCarry);
    bool executeLoadStoreSingle(uint16_t hw1, uint16_t hw2);
    void loadSingleValue(uint32_t kind, bool sign, uint32_t rt, uint32_t address);
    bool executeLoadStoreMultiple(uint16_t hw1, uint16_t hw2);
    bool executeDualOrExclusive(uint16_t hw1, uint16_t hw2);
    bool executeShiftedRegister(uint16_t hw1, uint16_t hw2);
    bool executeModifiedImmediate(uint16_t hw1, uint16_t hw2);
    bool executePlainImmediate(uint16_t hw1, uint16_t hw2);
    bool executeRegisterDataProcessing(uint16_t hw1, uint16_t hw2);
    bool executeMultiplyDivide(uint16_t hw1, uint16_t hw2);
    bool executeBranch32(uint16_t hw1, uint16_t hw2);
    bool executeSystem(uint16_t hw1, uint16_t hw2);

    bool conditionPassed(uint32_t cond) const;
    uint32_t readAluOperand(uint32_t index, uint32_t op) const;
    bool aluFromThumbOp(uint32_t aluOp, uint32_t rn, uint32_t operand2, uint32_t rd,
                        uint32_t shifterCarry);

    void setFlagsNZ(uint32_t result);
    void setFlagsNZC(uint32_t result, bool carry);
    void setFlagsArith(uint32_t result, bool carry, bool overflow);

    void branchTo(uint32_t target);
    void fault(const QString& message);
    void undefined16(uint16_t hw);
    void undefined32(uint16_t hw1, uint16_t hw2);

    // Architectural state.
    uint32_t r_[13] = {};
    uint32_t sp_ = 0;
    uint32_t lr_ = 0xFFFFFFFFu;
    uint32_t pc_ = 0;
    uint32_t xpsr_ = 0x01000000u;
    uint64_t cycles_ = 0;
    Bus* bus_ = nullptr;
    bool halted_ = false;
    bool faulted_ = false;
    QString faultMessage_;

    // Small system registers accessed through MRS/MSR; they are stored so
    // firmware that saves and restores them observes consistent values.
    uint32_t psp_ = 0;
    uint32_t primask_ = 0;
    uint32_t faultmask_ = 0;
    uint32_t basepri_ = 0;
    uint32_t control_ = 0;
    uint8_t itstate_ = 0;

    // Scratch state for the instruction currently being stepped.
    uint32_t instrPc_ = 0;
    uint32_t instrLen_ = 0;
    uint32_t instrCycles_ = 0;
    uint32_t nextPc_ = 0;
    bool branchTaken_ = false;
    bool loadStore_ = false;
    bool endItBlock_ = false;
    bool haltAfterStep_ = false;
};

} // namespace swmcu::sim
