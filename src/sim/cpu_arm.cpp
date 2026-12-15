// SPDX-License-Identifier: MIT
#include "cpu_arm.h"

#include <QString>
#include <QVariantMap>

#include <cstdint>

namespace swmcu::sim {
namespace {

constexpr uint32_t kFlagN = 1u << 31;
constexpr uint32_t kFlagZ = 1u << 30;
constexpr uint32_t kFlagC = 1u << 29;
constexpr uint32_t kFlagV = 1u << 28;
constexpr uint32_t kThumbBit = 1u << 24;
constexpr uint32_t kPcMask = 0xFFFFFFFEu;

// Data-processing operation numbers shared by the Thumb-1 ALU block and the
// Thumb-2 shifted-register / modified-immediate encodings.
enum AluOp : uint32_t {
    kAluAnd = 0,
    kAluBic = 1,
    kAluOrr = 2,
    kAluOrn = 3,
    kAluEor = 4,
    kAluAdd = 8,
    kAluAdc = 10,
    kAluSbc = 11,
    kAluSub = 13,
    kAluRsb = 14,
};

inline uint32_t signExtend(uint32_t value, unsigned bits)
{
    if (bits >= 32u) {
        return value;
    }
    const uint32_t sign = 1u << (bits - 1u);
    const uint32_t mask = (1u << bits) - 1u;
    value &= mask;
    return (value ^ sign) - sign;
}

inline uint32_t align4(uint32_t value)
{
    return value & ~3u;
}

inline uint32_t rotateRight(uint32_t value, unsigned amount)
{
    amount &= 31u;
    if (amount == 0u) {
        return value;
    }
    return (value >> amount) | (value << (32u - amount));
}

inline uint32_t arithmeticShiftRight(uint32_t value, uint32_t amount)
{
    if (amount == 0u) {
        return value;
    }
    if (amount >= 32u) {
        return (value & 0x80000000u) != 0u ? 0xFFFFFFFFu : 0u;
    }
    uint32_t result = value >> amount;
    if ((value & 0x80000000u) != 0u) {
        result |= ~(0xFFFFFFFFu >> amount);
    }
    return result;
}

inline uint32_t popcount32(uint32_t value)
{
    uint32_t count = 0;
    while (value != 0u) {
        value &= value - 1u;
        ++count;
    }
    return count;
}

inline uint32_t bitReverse32(uint32_t value)
{
    value = ((value & 0x55555555u) << 1) | ((value >> 1) & 0x55555555u);
    value = ((value & 0x33333333u) << 2) | ((value >> 2) & 0x33333333u);
    value = ((value & 0x0F0F0F0Fu) << 4) | ((value >> 4) & 0x0F0F0F0Fu);
    value = ((value & 0x00FF00FFu) << 8) | ((value >> 8) & 0x00FF00FFu);
    return (value << 16) | (value >> 16);
}

inline uint32_t countLeadingZeros(uint32_t value)
{
    if (value == 0u) {
        return 32u;
    }
    uint32_t count = 0;
    while ((value & 0x80000000u) == 0u) {
        value <<= 1;
        ++count;
    }
    return count;
}

inline uint32_t swapBytes32(uint32_t value)
{
    return ((value & 0x000000FFu) << 24) | ((value & 0x0000FF00u) << 8)
        | ((value & 0x00FF0000u) >> 8) | ((value & 0xFF000000u) >> 24);
}

inline uint32_t swapBytes16(uint32_t value)
{
    return ((value & 0x00FF00FFu) << 8) | ((value >> 8) & 0x00FF00FFu);
}

// Add with carry and the ARM overflow/carry rules. For subtraction the caller
// passes the inverted subtrahend and a carry-in of one.
uint32_t addWithCarry(uint32_t x, uint32_t y, uint32_t carryIn, bool& carryOut, bool& overflow)
{
    const uint64_t sum = static_cast<uint64_t>(x) + static_cast<uint64_t>(y) + carryIn;
    const uint32_t result = static_cast<uint32_t>(sum);
    carryOut = (sum >> 32) != 0u;
    overflow = (((~(x ^ y) & (x ^ result)) >> 31) & 1u) != 0u;
    return result;
}

inline uint8_t advanceItState(uint8_t state)
{
    if ((state & 0x7u) == 0u) {
        return 0u;
    }
    return static_cast<uint8_t>((state & 0xE0u) | ((state << 1) & 0x1Fu));
}

inline QString hex32(uint32_t value)
{
    return QStringLiteral("0x%1").arg(static_cast<qulonglong>(value), 8, 16, QLatin1Char('0'));
}

inline QString hex16(uint32_t value)
{
    return QStringLiteral("0x%1").arg(static_cast<qulonglong>(value), 4, 16, QLatin1Char('0'));
}

// LSL with the ARM Shift_C conventions; amount 0 leaves the value and the
// carry flag unchanged.
void applyLsl(uint32_t value, uint32_t amount, uint32_t carryIn, uint32_t& result, bool& carryOut)
{
    if (amount == 0u) {
        result = value;
        carryOut = carryIn != 0u;
        return;
    }
    if (amount < 32u) {
        result = value << amount;
        carryOut = ((value >> (32u - amount)) & 1u) != 0u;
        return;
    }
    if (amount == 32u) {
        result = 0u;
        carryOut = (value & 1u) != 0u;
        return;
    }
    result = 0u;
    carryOut = false;
}

// LSR. Immediate callers pass 32 for an encoded shift of zero; register
// callers pass the raw low byte of the register, where 0 means no shift.
void applyLsr(uint32_t value, uint32_t amount, uint32_t carryIn, uint32_t& result, bool& carryOut)
{
    if (amount == 0u) {
        result = value;
        carryOut = carryIn != 0u;
        return;
    }
    if (amount < 32u) {
        result = value >> amount;
        carryOut = ((value >> (amount - 1u)) & 1u) != 0u;
        return;
    }
    if (amount == 32u) {
        result = 0u;
        carryOut = ((value >> 31) & 1u) != 0u;
        return;
    }
    result = 0u;
    carryOut = false;
}

// ASR. Same amount conventions as applyLsr().
void applyAsr(uint32_t value, uint32_t amount, uint32_t carryIn, uint32_t& result, bool& carryOut)
{
    if (amount == 0u) {
        result = value;
        carryOut = carryIn != 0u;
        return;
    }
    if (amount < 32u) {
        result = arithmeticShiftRight(value, amount);
        carryOut = ((value >> (amount - 1u)) & 1u) != 0u;
        return;
    }
    const bool negative = (value & 0x80000000u) != 0u;
    result = negative ? 0xFFFFFFFFu : 0u;
    carryOut = negative;
}

// ROR with an immediate shift amount; amount 0 encodes RRX.
void applyRorImmediate(uint32_t value, uint32_t amount, uint32_t carryIn, uint32_t& result, bool& carryOut)
{
    if (amount == 0u) {
        result = (carryIn << 31) | (value >> 1);
        carryOut = (value & 1u) != 0u;
        return;
    }
    result = rotateRight(value, amount);
    carryOut = ((value >> (amount - 1u)) & 1u) != 0u;
}

// ROR by a register value in the low byte; 0 means no shift.
void applyRorRegister(uint32_t value, uint32_t amount, uint32_t carryIn, uint32_t& result, bool& carryOut)
{
    if (amount == 0u) {
        result = value;
        carryOut = carryIn != 0u;
        return;
    }
    const uint32_t shift = amount & 31u;
    if (shift == 0u) {
        result = value;
        carryOut = ((value >> 31) & 1u) != 0u;
        return;
    }
    result = rotateRight(value, shift);
    carryOut = ((value >> (shift - 1u)) & 1u) != 0u;
}

// ThumbExpandImm_C for the 12-bit modified-immediate field.
uint32_t expandModifiedImmediate(uint32_t imm12, uint32_t carryIn, bool& carryOut)
{
    if ((imm12 & 0xC00u) == 0u) {
        const uint32_t imm8 = imm12 & 0xFFu;
        carryOut = carryIn != 0u;
        switch ((imm12 >> 8) & 3u) {
        case 0u:
            return imm8;
        case 1u:
            return (imm8 << 16) | imm8;
        case 2u:
            return (imm8 << 24) | (imm8 << 8);
        default:
            return imm8 * 0x01010101u;
        }
    }
    const uint32_t unrotated = 0x80u | (imm12 & 0x7Fu);
    const uint32_t rotation = (imm12 >> 7) & 0x1Fu;
    const uint32_t result = rotateRight(unrotated, rotation);
    carryOut = (rotation == 0u) ? (carryIn != 0u) : ((result & 0x80000000u) != 0u);
    return result;
}

} // namespace

ArmCpu::ArmCpu() = default;

QString ArmCpu::architecture() const
{
    return QStringLiteral("arm");
}

QString ArmCpu::coreName() const
{
    return QStringLiteral("Cortex-M3 / M0+ (Thumb-2)");
}

void ArmCpu::reset(Bus& bus)
{
    bus_ = &bus;
    for (uint32_t& value : r_) {
        value = 0u;
    }
    sp_ = 0u;
    lr_ = 0xFFFFFFFFu;
    pc_ = 0u;
    xpsr_ = kThumbBit;
    cycles_ = 0u;
    halted_ = false;
    faulted_ = false;
    faultMessage_.clear();

    psp_ = 0u;
    primask_ = 0u;
    faultmask_ = 0u;
    basepri_ = 0u;
    control_ = 0u;
    itstate_ = 0u;

    instrPc_ = 0u;
    instrLen_ = 0u;
    instrCycles_ = 0u;
    nextPc_ = 0u;
    branchTaken_ = false;
    loadStore_ = false;
    endItBlock_ = false;
    haltAfterStep_ = false;

    const uint32_t boot = bus.bootAddress();
    sp_ = bus.read32(boot, 0u);
    const uint32_t resetVector = bus.read32(boot + 4u, 0u);
    pc_ = resetVector & kPcMask;

    if ((sp_ & 3u) != 0u) {
        fault(QStringLiteral("invalid reset vector: initial SP %1 is not word-aligned").arg(hex32(sp_)));
        return;
    }
    if (pc_ > 0xFFFFFFFCu) {
        fault(QStringLiteral("invalid reset vector: reset handler %1 is out of range").arg(hex32(pc_)));
        return;
    }
    if (!bus.isExecutable(pc_)) {
        fault(QStringLiteral("instruction fetch from unmapped address %1").arg(hex32(pc_)));
        return;
    }
}

uint64_t ArmCpu::run(uint64_t maxCycles)
{
    if (bus_ == nullptr || faulted_ || halted_ || maxCycles == 0u) {
        return 0u;
    }
    const uint64_t start = cycles_;
    while (cycles_ - start < maxCycles) {
        const StepResult result = step();
        if (result == StepResult::Fault) {
            break;
        }
        if (result == StepResult::Halt) {
            // WFI/WFE: sleep for the rest of the budget so time-based
            // peripherals advance while the core is idle.
            if (cycles_ - start < maxCycles) {
                cycles_ = start + maxCycles;
            }
            break;
        }
    }
    return cycles_ - start;
}

uint32_t ArmCpu::pc() const
{
    return pc_;
}

uint64_t ArmCpu::cycles() const
{
    return cycles_;
}

bool ArmCpu::halted() const
{
    return halted_;
}

bool ArmCpu::faulted() const
{
    return faulted_;
}

QString ArmCpu::faultMessage() const
{
    return faultMessage_;
}

QVariantMap ArmCpu::debugState() const
{
    QVariantMap state;
    for (int index = 0; index < 13; ++index) {
        state.insert(QStringLiteral("r%1").arg(index), r_[index]);
    }
    state.insert(QStringLiteral("sp"), sp_);
    state.insert(QStringLiteral("lr"), lr_);
    state.insert(QStringLiteral("pc"), pc_);
    state.insert(QStringLiteral("xpsr"), xpsr_);
    state.insert(QStringLiteral("cycles"), QVariant::fromValue<qulonglong>(cycles_));
    return state;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

uint32_t ArmCpu::readReg(uint32_t index) const
{
    switch (index) {
    case 13u:
        return sp_;
    case 14u:
        return lr_;
    case 15u:
        return instrPc_ + 4u;
    default:
        return r_[index];
    }
}

void ArmCpu::writeReg(uint32_t index, uint32_t value)
{
    switch (index) {
    case 13u:
        sp_ = value;
        break;
    case 14u:
        lr_ = value;
        break;
    case 15u:
        // Callers handle writes to the PC explicitly; never fall through.
        break;
    default:
        r_[index] = value;
        break;
    }
}

uint8_t ArmCpu::readByte(uint32_t address)
{
    return bus_->read8(address, cycles_);
}

uint16_t ArmCpu::readHalf(uint32_t address)
{
    return bus_->read16(address, cycles_);
}

uint32_t ArmCpu::readWord(uint32_t address)
{
    return bus_->read32(address, cycles_);
}

void ArmCpu::writeByte(uint32_t address, uint8_t value)
{
    bus_->write8(address, value, cycles_);
}

void ArmCpu::writeHalf(uint32_t address, uint16_t value)
{
    bus_->write16(address, value, cycles_);
}

void ArmCpu::writeWord(uint32_t address, uint32_t value)
{
    bus_->write32(address, value, cycles_);
}

bool ArmCpu::conditionPassed(uint32_t cond) const
{
    const bool n = (xpsr_ & kFlagN) != 0u;
    const bool z = (xpsr_ & kFlagZ) != 0u;
    const bool c = (xpsr_ & kFlagC) != 0u;
    const bool v = (xpsr_ & kFlagV) != 0u;
    switch (cond & 0xFu) {
    case 0u:
        return z;
    case 1u:
        return !z;
    case 2u:
        return c;
    case 3u:
        return !c;
    case 4u:
        return n;
    case 5u:
        return !n;
    case 6u:
        return v;
    case 7u:
        return !v;
    case 8u:
        return c && !z;
    case 9u:
        return !c || z;
    case 10u:
        return n == v;
    case 11u:
        return n != v;
    case 12u:
        return !z && (n == v);
    case 13u:
        return z || (n != v);
    case 14u:
        return true;
    default:
        return false;
    }
}

void ArmCpu::setFlagsNZ(uint32_t result)
{
    xpsr_ &= ~(kFlagN | kFlagZ);
    if ((result & 0x80000000u) != 0u) {
        xpsr_ |= kFlagN;
    }
    if (result == 0u) {
        xpsr_ |= kFlagZ;
    }
}

void ArmCpu::setFlagsNZC(uint32_t result, bool carry)
{
    setFlagsNZ(result);
    xpsr_ &= ~kFlagC;
    if (carry) {
        xpsr_ |= kFlagC;
    }
}

void ArmCpu::setFlagsArith(uint32_t result, bool carry, bool overflow)
{
    setFlagsNZC(result, carry);
    xpsr_ &= ~kFlagV;
    if (overflow) {
        xpsr_ |= kFlagV;
    }
}

void ArmCpu::branchTo(uint32_t target)
{
    nextPc_ = target & kPcMask;
    branchTaken_ = true;
    endItBlock_ = true;
    instrCycles_ += 1u;
}

void ArmCpu::fault(const QString& message)
{
    faulted_ = true;
    faultMessage_ = message;
}

void ArmCpu::undefined16(uint16_t hw)
{
    fault(QStringLiteral("undefined Thumb instruction %1 at %2").arg(hex16(hw), hex32(instrPc_)));
}

void ArmCpu::undefined32(uint16_t hw1, uint16_t hw2)
{
    fault(QStringLiteral("undefined or unsupported Thumb-2 instruction %1%2 at %3")
              .arg(hex16(hw1), hex16(hw2), hex32(instrPc_)));
}

// Reads Rn for a data-processing operation. Rn == 15 is the MOV/MVN form for
// ORR/ORN, an aligned PC-relative base for ADD/SUB, and otherwise reads the PC.
uint32_t ArmCpu::readAluOperand(uint32_t index, uint32_t op) const
{
    if (index == 15u) {
        if (op == kAluOrr || op == kAluOrn) {
            return 0u;
        }
        if (op == kAluAdd || op == kAluSub) {
            return align4(instrPc_ + 4u);
        }
        return instrPc_ + 4u;
    }
    return readReg(index);
}

// Executes one of the shared data-processing operations. Returns false when
// the encoding is undefined or would write the PC illegally.
bool ArmCpu::executeDataProcessing(uint32_t op, uint32_t rn, uint32_t operand2, uint32_t rd,
                                   bool setFlags, uint32_t shifterCarry)
{
    const bool carryIn = (xpsr_ & kFlagC) != 0u;
    uint32_t result = 0u;
    bool carryOut = false;
    bool overflow = false;
    bool arithmetic = false;

    switch (op) {
    case kAluAnd:
        result = rn & operand2;
        break;
    case kAluBic:
        result = rn & ~operand2;
        break;
    case kAluOrr:
        result = rn | operand2;
        break;
    case kAluOrn:
        result = rn | ~operand2;
        break;
    case kAluEor:
        result = rn ^ operand2;
        break;
    case kAluAdd:
        result = addWithCarry(rn, operand2, 0u, carryOut, overflow);
        arithmetic = true;
        break;
    case kAluAdc:
        result = addWithCarry(rn, operand2, carryIn ? 1u : 0u, carryOut, overflow);
        arithmetic = true;
        break;
    case kAluSbc:
        result = addWithCarry(rn, ~operand2, carryIn ? 1u : 0u, carryOut, overflow);
        arithmetic = true;
        break;
    case kAluSub:
        result = addWithCarry(rn, ~operand2, 1u, carryOut, overflow);
        arithmetic = true;
        break;
    case kAluRsb:
        result = addWithCarry(operand2, ~rn, 1u, carryOut, overflow);
        arithmetic = true;
        break;
    default:
        return false;
    }

    const bool flagOnly = (rd == 15u);
    if (flagOnly && !(setFlags && (op == kAluAnd || op == kAluEor || op == kAluAdd || op == kAluSub))) {
        return false;
    }
    if (setFlags) {
        if (arithmetic) {
            setFlagsArith(result, carryOut, overflow);
        } else {
            setFlagsNZC(result, shifterCarry != 0u);
        }
    }
    if (!flagOnly) {
        writeReg(rd, result);
    }
    return true;
}

// Thumb-1 data-processing instructions always update the flags.
bool ArmCpu::aluFromThumbOp(uint32_t aluOp, uint32_t rn, uint32_t operand2, uint32_t rd,
                            uint32_t shifterCarry)
{
    return executeDataProcessing(aluOp, rn, operand2, rd, true, shifterCarry);
}

// ---------------------------------------------------------------------------
// Instruction stepping
// ---------------------------------------------------------------------------

ArmCpu::StepResult ArmCpu::step()
{
    const uint32_t curPc = pc_;
    if ((curPc & 1u) != 0u) {
        fault(QStringLiteral("PC %1 is not halfword-aligned (Thumb state required)").arg(hex32(curPc)));
        return StepResult::Fault;
    }
    if (curPc > 0xFFFFFFFCu) {
        fault(QStringLiteral("instruction fetch from out-of-range address %1").arg(hex32(curPc)));
        return StepResult::Fault;
    }
    if (!bus_->isExecutable(curPc)) {
        fault(QStringLiteral("instruction fetch from unmapped address %1").arg(hex32(curPc)));
        return StepResult::Fault;
    }

    const uint16_t hw1 = bus_->read16(curPc, cycles_);
    const bool is32 = hw1 >= 0xE800u;
    uint16_t hw2 = 0u;
    if (is32) {
        if (curPc > 0xFFFFFFFAu) {
            fault(QStringLiteral("instruction fetch crosses the end of the address space at %1").arg(hex32(curPc)));
            return StepResult::Fault;
        }
        if (!bus_->isExecutable(curPc + 2u)) {
            fault(QStringLiteral("instruction fetch from unmapped address %1").arg(hex32(curPc + 2u)));
            return StepResult::Fault;
        }
        hw2 = bus_->read16(curPc + 2u, cycles_);
    }

    const uint32_t length = is32 ? 4u : 2u;
    instrPc_ = curPc;
    instrLen_ = length;
    instrCycles_ = is32 ? 2u : 1u;
    nextPc_ = curPc + length;
    branchTaken_ = false;
    loadStore_ = false;
    endItBlock_ = false;
    haltAfterStep_ = false;

    if (itstate_ != 0u) {
        const uint32_t cond = (itstate_ >> 4) & 0xFu;
        if (!conditionPassed(cond)) {
            // Instruction is in a failing IT slot: fetch it, do not execute.
            itstate_ = advanceItState(itstate_);
            cycles_ += instrCycles_;
            pc_ = nextPc_;
            return StepResult::Ok;
        }
        itstate_ = advanceItState(itstate_);
    }

    const bool ok = is32 ? execute32(hw1, hw2) : execute16(hw1);
    if (!ok || faulted_) {
        return StepResult::Fault;
    }
    if (loadStore_) {
        instrCycles_ += 1u;
    }
    if (endItBlock_) {
        itstate_ = 0u;
    }
    if (haltAfterStep_) {
        pc_ = nextPc_;
        cycles_ += instrCycles_;
        halted_ = true;
        return StepResult::Halt;
    }
    pc_ = nextPc_;
    cycles_ += instrCycles_;
    return StepResult::Ok;
}

// ---------------------------------------------------------------------------
// 16-bit Thumb decoding
// ---------------------------------------------------------------------------

bool ArmCpu::execute16(uint16_t hw)
{
    // Shift by immediate, ADD/SUB register, ADD/SUB 3-bit immediate.
    if ((hw & 0xE000u) == 0x0000u) {
        const uint32_t kind = (hw >> 11) & 3u;
        if (kind != 3u) {
            const uint32_t rd = hw & 7u;
            const uint32_t rm = (hw >> 3) & 7u;
            const uint32_t imm5 = (hw >> 6) & 0x1Fu;
            const uint32_t value = readReg(rm);
            const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
            uint32_t result = 0u;
            bool carryOut = false;
            if (kind == 0u) {
                applyLsl(value, imm5, carryIn, result, carryOut);
            } else if (kind == 1u) {
                applyLsr(value, imm5 == 0u ? 32u : imm5, carryIn, result, carryOut);
            } else {
                applyAsr(value, imm5 == 0u ? 32u : imm5, carryIn, result, carryOut);
            }
            writeReg(rd, result);
            setFlagsNZC(result, carryOut);
            return true;
        }
        const uint32_t subop = (hw >> 9) & 3u;
        const uint32_t rd = hw & 7u;
        const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
        if (subop == 0u || subop == 1u) {
            const uint32_t rm = (hw >> 6) & 7u;
            const uint32_t rn = (hw >> 3) & 7u;
            return aluFromThumbOp(subop == 0u ? kAluAdd : kAluSub, readReg(rn), readReg(rm), rd, carryIn);
        }
        const uint32_t imm3 = (hw >> 6) & 7u;
        const uint32_t rn = (hw >> 3) & 7u;
        return aluFromThumbOp(subop == 2u ? kAluAdd : kAluSub, readReg(rn), imm3, rd, carryIn);
    }

    // MOV/CMP/ADD/SUB with 8-bit immediate (encodings 0x2000..0x3FFF).
    if ((hw & 0xE000u) == 0x2000u) {
        const uint32_t rd = (hw >> 8) & 7u;
        const uint32_t imm8 = hw & 0xFFu;
        const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
        switch ((hw >> 11) & 3u) {
        case 0u: // MOVS Rd, #imm8
            return aluFromThumbOp(kAluOrr, 0u, imm8, rd, carryIn);
        case 1u: // CMP Rn, #imm8
            return aluFromThumbOp(kAluSub, readReg(rd), imm8, 15u, carryIn);
        case 2u: // ADDS Rd, #imm8
            return aluFromThumbOp(kAluAdd, readReg(rd), imm8, rd, carryIn);
        default: // SUBS Rd, #imm8
            return aluFromThumbOp(kAluSub, readReg(rd), imm8, rd, carryIn);
        }
    }

    // ALU operations.
    if ((hw & 0xFC00u) == 0x4000u) {
        const uint32_t alu = (hw >> 6) & 0xFu;
        const uint32_t rm = (hw >> 3) & 7u;
        const uint32_t rdn = hw & 7u;
        const uint32_t a = readReg(rdn);
        const uint32_t b = readReg(rm);
        const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
        uint32_t result = 0u;
        bool carryOut = false;
        switch (alu) {
        case 0u:
            return aluFromThumbOp(kAluAnd, a, b, rdn, carryIn);
        case 1u:
            return aluFromThumbOp(kAluEor, a, b, rdn, carryIn);
        case 2u:
            applyLsl(a, b & 0xFFu, carryIn, result, carryOut);
            writeReg(rdn, result);
            setFlagsNZC(result, carryOut);
            return true;
        case 3u:
            applyLsr(a, b & 0xFFu, carryIn, result, carryOut);
            writeReg(rdn, result);
            setFlagsNZC(result, carryOut);
            return true;
        case 4u:
            applyAsr(a, b & 0xFFu, carryIn, result, carryOut);
            writeReg(rdn, result);
            setFlagsNZC(result, carryOut);
            return true;
        case 5u:
            return aluFromThumbOp(kAluAdc, a, b, rdn, carryIn);
        case 6u:
            return aluFromThumbOp(kAluSbc, a, b, rdn, carryIn);
        case 7u:
            applyRorRegister(a, b & 0xFFu, carryIn, result, carryOut);
            writeReg(rdn, result);
            setFlagsNZC(result, carryOut);
            return true;
        case 8u: // TST
            return aluFromThumbOp(kAluAnd, a, b, 15u, carryIn);
        case 9u: // NEGS
            return aluFromThumbOp(kAluSub, 0u, b, rdn, carryIn);
        case 10u: // CMP
            return aluFromThumbOp(kAluSub, a, b, 15u, carryIn);
        case 11u: // CMN
            return aluFromThumbOp(kAluAdd, a, b, 15u, carryIn);
        case 12u:
            return aluFromThumbOp(kAluOrr, a, b, rdn, carryIn);
        case 13u: // MULS: sets N and Z only.
            writeReg(rdn, a * b);
            setFlagsNZ(a * b);
            return true;
        case 14u:
            return aluFromThumbOp(kAluBic, a, b, rdn, carryIn);
        default: // MVNS
            return aluFromThumbOp(kAluOrn, 0u, b, rdn, carryIn);
        }
    }

    // High-register operations and branch exchange.
    if ((hw & 0xFC00u) == 0x4400u) {
        const uint32_t subop = (hw >> 8) & 3u;
        const uint32_t d = (hw >> 7) & 1u;
        const uint32_t rm = (hw >> 3) & 0xFu;
        const uint32_t rd = (d << 3) | (hw & 7u);
        const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
        switch (subop) {
        case 0u: { // ADD (high register)
            const uint32_t a = readReg(rd);
            const uint32_t b = readReg(rm);
            if (rd == 15u) {
                branchTo(a + b);
                return true;
            }
            return executeDataProcessing(kAluAdd, a, b, rd, false, carryIn);
        }
        case 1u: { // CMP (high register)
            if (rd == 15u || rm == 15u) {
                fault(QStringLiteral("CMP with PC operand at %1").arg(hex32(instrPc_)));
                return false;
            }
            return executeDataProcessing(kAluSub, readReg(rd), readReg(rm), 15u, true, carryIn);
        }
        case 2u: { // MOV (high register)
            const uint32_t value = readReg(rm);
            if (rd == 15u) {
                branchTo(value);
                return true;
            }
            writeReg(rd, value);
            return true;
        }
        default: { // BX / BLX
            if ((hw & 7u) != 0u) {
                undefined16(hw);
                return false;
            }
            const uint32_t target = readReg(rm);
            if ((target & 1u) == 0u) {
                fault(QStringLiteral("branch to non-Thumb address %1 (BX/BLX requires bit 0 set) at %2")
                          .arg(hex32(target), hex32(instrPc_)));
                return false;
            }
            if (d != 0u) {
                lr_ = (instrPc_ + 2u) | 1u;
            }
            branchTo(target);
            return true;
        }
        }
    }

    // LDR (literal).
    if ((hw & 0xF800u) == 0x4800u) {
        const uint32_t rt = (hw >> 8) & 7u;
        const uint32_t imm8 = hw & 0xFFu;
        const uint32_t address = align4(instrPc_ + 4u) + (imm8 << 2);
        writeReg(rt, readWord(address));
        loadStore_ = true;
        return true;
    }

    // Load/store with register offset.
    if ((hw & 0xF000u) == 0x5000u) {
        const uint32_t kind = (hw >> 9) & 7u;
        const uint32_t rm = (hw >> 6) & 7u;
        const uint32_t rn = (hw >> 3) & 7u;
        const uint32_t rt = hw & 7u;
        const uint32_t address = readReg(rn) + readReg(rm);
        switch (kind) {
        case 0u:
            writeWord(address, readReg(rt));
            break;
        case 1u:
            writeHalf(address, static_cast<uint16_t>(readReg(rt)));
            break;
        case 2u:
            writeByte(address, static_cast<uint8_t>(readReg(rt)));
            break;
        case 3u:
            writeReg(rt, signExtend(readByte(address), 8u));
            break;
        case 4u:
            writeReg(rt, readWord(address));
            break;
        case 5u:
            writeReg(rt, readHalf(address));
            break;
        case 6u:
            writeReg(rt, readByte(address));
            break;
        default:
            writeReg(rt, signExtend(readHalf(address), 16u));
            break;
        }
        loadStore_ = true;
        return true;
    }

    // Load/store with immediate offset: word, byte, halfword.
    if ((hw & 0xF000u) == 0x6000u || (hw & 0xF000u) == 0x7000u || (hw & 0xF000u) == 0x8000u) {
        const uint32_t group = (hw >> 12) & 0xFu;
        const bool isLoad = ((hw >> 11) & 1u) != 0u;
        const uint32_t imm5 = (hw >> 6) & 0x1Fu;
        const uint32_t rn = (hw >> 3) & 7u;
        const uint32_t rt = hw & 7u;
        uint32_t address = readReg(rn);
        if (group == 6u) {
            address += imm5 << 2;
        } else if (group == 7u) {
            address += imm5;
        } else {
            address += imm5 << 1;
        }
        if (group == 6u) {
            if (isLoad) {
                writeReg(rt, readWord(address));
            } else {
                writeWord(address, readReg(rt));
            }
        } else if (group == 7u) {
            if (isLoad) {
                writeReg(rt, readByte(address));
            } else {
                writeByte(address, static_cast<uint8_t>(readReg(rt)));
            }
        } else {
            if (isLoad) {
                writeReg(rt, readHalf(address));
            } else {
                writeHalf(address, static_cast<uint16_t>(readReg(rt)));
            }
        }
        loadStore_ = true;
        return true;
    }

    // SP-relative load/store.
    if ((hw & 0xF000u) == 0x9000u) {
        const bool isLoad = ((hw >> 11) & 1u) != 0u;
        const uint32_t rt = (hw >> 8) & 7u;
        const uint32_t address = sp_ + ((hw & 0xFFu) << 2);
        if (isLoad) {
            writeReg(rt, readWord(address));
        } else {
            writeWord(address, readReg(rt));
        }
        loadStore_ = true;
        return true;
    }

    // ADR and ADD Rd, SP, #imm8*4.
    if ((hw & 0xF000u) == 0xA000u) {
        const bool useSp = ((hw >> 11) & 1u) != 0u;
        const uint32_t rd = (hw >> 8) & 7u;
        const uint32_t imm = (hw & 0xFFu) << 2;
        const uint32_t base = useSp ? sp_ : align4(instrPc_ + 4u);
        writeReg(rd, base + imm);
        return true;
    }

    // Miscellaneous 16-bit instructions.
    if ((hw & 0xF000u) == 0xB000u) {
        // ADD/SUB SP, #imm7*4.
        if ((hw & 0xFF00u) == 0xB000u) {
            const uint32_t imm = (hw & 0x7Fu) << 2;
            if ((hw & 0x80u) != 0u) {
                if (sp_ < imm) {
                    fault(QStringLiteral("SUB SP underflows the stack pointer at %1").arg(hex32(instrPc_)));
                    return false;
                }
                sp_ -= imm;
            } else {
                sp_ += imm;
            }
            return true;
        }

        // Sign/zero extend.
        if ((hw & 0xFF00u) == 0xB200u) {
            const uint32_t rm = (hw >> 3) & 7u;
            const uint32_t rd = hw & 7u;
            const uint32_t value = readReg(rm);
            switch ((hw >> 6) & 3u) {
            case 0u:
                writeReg(rd, signExtend(value, 16u));
                break;
            case 1u:
                writeReg(rd, signExtend(value, 8u));
                break;
            case 2u:
                writeReg(rd, value & 0xFFFFu);
                break;
            default:
                writeReg(rd, value & 0xFFu);
                break;
            }
            return true;
        }

        // CBZ / CBNZ.
        if ((hw & 0xF500u) == 0xB100u) {
            const bool nonZero = ((hw >> 11) & 1u) != 0u;
            const uint32_t i = (hw >> 9) & 1u;
            const uint32_t imm5 = (hw >> 3) & 0x1Fu;
            const uint32_t rn = hw & 7u;
            const uint32_t offset = signExtend((i << 6) | (imm5 << 1), 7u);
            const bool isZero = readReg(rn) == 0u;
            if (nonZero ? !isZero : isZero) {
                branchTo(instrPc_ + 4u + offset);
            }
            return true;
        }

        // PUSH.
        if ((hw & 0xFE00u) == 0xB400u) {
            const uint32_t regs = hw & 0xFFu;
            const bool includeLr = ((hw >> 8) & 1u) != 0u;
            if (regs == 0u && !includeLr) {
                undefined16(hw);
                return false;
            }
            if ((sp_ & 3u) != 0u) {
                fault(QStringLiteral("unaligned stack pointer %1 in PUSH at %2").arg(hex32(sp_), hex32(instrPc_)));
                return false;
            }
            const uint32_t count = popcount32(regs) + (includeLr ? 1u : 0u);
            const uint32_t bytes = count * 4u;
            if (sp_ < bytes) {
                fault(QStringLiteral("PUSH at %1 underflows the stack pointer %2").arg(hex32(instrPc_), hex32(sp_)));
                return false;
            }
            const uint32_t newSp = sp_ - bytes;
            uint32_t address = newSp;
            for (uint32_t index = 0; index < 8u; ++index) {
                if ((regs & (1u << index)) != 0u) {
                    writeWord(address, r_[index]);
                    address += 4u;
                }
            }
            if (includeLr) {
                writeWord(address, lr_);
            }
            sp_ = newSp;
            loadStore_ = true;
            return true;
        }

        // REV / REV16 / REVSH.
        if ((hw & 0xFF00u) == 0xBA00u) {
            const uint32_t rm = (hw >> 3) & 7u;
            const uint32_t rd = hw & 7u;
            const uint32_t value = readReg(rm);
            switch ((hw >> 6) & 3u) {
            case 0u:
                writeReg(rd, swapBytes32(value));
                break;
            case 1u:
                writeReg(rd, swapBytes16(value));
                break;
            case 3u:
                writeReg(rd, signExtend(((value & 0xFFu) << 8) | ((value >> 8) & 0xFFu), 16u));
                break;
            default:
                undefined16(hw);
                return false;
            }
            return true;
        }

        // POP.
        if ((hw & 0xFE00u) == 0xBC00u) {
            const uint32_t regs = hw & 0xFFu;
            const bool includePc = ((hw >> 8) & 1u) != 0u;
            if (regs == 0u && !includePc) {
                undefined16(hw);
                return false;
            }
            if ((sp_ & 3u) != 0u) {
                fault(QStringLiteral("unaligned stack pointer %1 in POP at %2").arg(hex32(sp_), hex32(instrPc_)));
                return false;
            }
            const uint32_t count = popcount32(regs) + (includePc ? 1u : 0u);
            const uint32_t bytes = count * 4u;
            const uint32_t base = sp_;
            if (base > 0xFFFFFFFFu - (bytes - 1u)) {
                fault(QStringLiteral("POP at %1 reads beyond the address space").arg(hex32(instrPc_)));
                return false;
            }
            uint32_t address = base;
            for (uint32_t index = 0; index < 8u; ++index) {
                if ((regs & (1u << index)) != 0u) {
                    r_[index] = readWord(address);
                    address += 4u;
                }
            }
            uint32_t loadedPc = 0u;
            if (includePc) {
                loadedPc = readWord(address) & kPcMask;
            }
            sp_ = base + bytes;
            if (includePc) {
                nextPc_ = loadedPc;
                endItBlock_ = true;
            }
            loadStore_ = true;
            return true;
        }

        // BKPT.
        if ((hw & 0xFF00u) == 0xBE00u) {
            fault(QStringLiteral("BKPT #%1 at %2 (debug break / semihosting is not supported)")
                      .arg(hex16(hw & 0xFFu), hex32(instrPc_)));
            return false;
        }

        // IT and hints.
        if ((hw & 0xFF00u) == 0xBF00u) {
            const uint32_t mask = hw & 0xFu;
            if (mask == 0u) {
                switch ((hw >> 4) & 0xFu) {
                case 0u: // NOP
                case 1u: // YIELD
                case 4u: // SEV
                    return true;
                case 2u: // WFE
                case 3u: // WFI
                    haltAfterStep_ = true;
                    return true;
                default:
                    undefined16(hw);
                    return false;
                }
            }
            if (itstate_ != 0u) {
                fault(QStringLiteral("IT instruction inside an IT block at %1").arg(hex32(instrPc_)));
                return false;
            }
            const uint32_t cond = (hw >> 4) & 0xFu;
            if (cond == 0xFu) {
                fault(QStringLiteral("IT instruction with reserved condition at %1").arg(hex32(instrPc_)));
                return false;
            }
            itstate_ = static_cast<uint8_t>((cond << 4) | mask);
            return true;
        }

        // CPS: interrupts are not modelled, but PRIMASK/FAULTMASK are tracked.
        if ((hw & 0xFFE0u) == 0xB660u) {
            const bool disable = ((hw >> 4) & 1u) != 0u;
            if ((hw & 0x2u) != 0u) {
                primask_ = disable ? 1u : 0u;
            }
            if ((hw & 0x1u) != 0u) {
                faultmask_ = disable ? 1u : 0u;
            }
            return true;
        }

        undefined16(hw);
        return false;
    }

    // STMIA / LDMIA.
    if ((hw & 0xF000u) == 0xC000u) {
        const bool isLoad = ((hw >> 11) & 1u) != 0u;
        const uint32_t rn = (hw >> 8) & 7u;
        const uint32_t regs = hw & 0xFFu;
        if (regs == 0u) {
            undefined16(hw);
            return false;
        }
        const uint32_t base = readReg(rn);
        if ((base & 3u) != 0u) {
            fault(QStringLiteral("unaligned LDM/STM address %1 at %2").arg(hex32(base), hex32(instrPc_)));
            return false;
        }
        const uint32_t count = popcount32(regs);
        if (base > 0xFFFFFFFFu - (count * 4u - 1u)) {
            fault(QStringLiteral("LDM/STM at %1 reads or writes beyond the address space").arg(hex32(instrPc_)));
            return false;
        }
        if (isLoad) {
            uint32_t values[8] = {};
            uint32_t address = base;
            for (uint32_t index = 0; index < 8u; ++index) {
                if ((regs & (1u << index)) != 0u) {
                    values[index] = readWord(address);
                    address += 4u;
                }
            }
            for (uint32_t index = 0; index < 8u; ++index) {
                if ((regs & (1u << index)) != 0u) {
                    r_[index] = values[index];
                }
            }
            if ((regs & (1u << rn)) == 0u) {
                r_[rn] = base + count * 4u;
            }
        } else {
            uint32_t address = base;
            for (uint32_t index = 0; index < 8u; ++index) {
                if ((regs & (1u << index)) != 0u) {
                    writeWord(address, r_[index]);
                    address += 4u;
                }
            }
            r_[rn] = base + count * 4u;
        }
        loadStore_ = true;
        return true;
    }

    // Conditional branch, UDF and SVC.
    if ((hw & 0xF000u) == 0xD000u) {
        const uint32_t cond = (hw >> 8) & 0xFu;
        const uint32_t imm8 = hw & 0xFFu;
        if (cond < 0xEu) {
            if (conditionPassed(cond)) {
                const uint32_t offset = signExtend(imm8 << 1, 9u);
                branchTo(instrPc_ + 4u + offset);
            }
            return true;
        }
        if (cond == 0xEu) {
            fault(QStringLiteral("undefined instruction (UDF) %1 at %2").arg(hex16(hw), hex32(instrPc_)));
            return false;
        }
        fault(QStringLiteral("SVC #%1 at %2 (exceptions are not modeled)").arg(hex16(imm8), hex32(instrPc_)));
        return false;
    }

    // Unconditional branch.
    if ((hw & 0xF800u) == 0xE000u) {
        const uint32_t offset = signExtend((hw & 0x7FFu) << 1, 12u);
        branchTo(instrPc_ + 4u + offset);
        return true;
    }

    undefined16(hw);
    return false;
}

// ---------------------------------------------------------------------------
// 32-bit Thumb-2 decoding
// ---------------------------------------------------------------------------

bool ArmCpu::execute32(uint16_t hw1, uint16_t hw2)
{
    if ((hw1 & 0xF800u) == 0xE800u) {
        if ((hw1 & 0xFE00u) == 0xEA00u) {
            return executeShiftedRegister(hw1, hw2);
        }
        if ((hw1 & 0xFE40u) == 0xE800u) {
            return executeLoadStoreMultiple(hw1, hw2);
        }
        if ((hw1 & 0xFE40u) == 0xE840u) {
            return executeDualOrExclusive(hw1, hw2);
        }
        undefined32(hw1, hw2);
        return false;
    }
    if ((hw1 & 0xFE00u) == 0xF800u) {
        return executeLoadStoreSingle(hw1, hw2);
    }
    if ((hw1 & 0xF800u) == 0xF000u) {
        if ((hw2 & 0x8000u) != 0u) {
            return executeBranch32(hw1, hw2);
        }
        if ((hw1 & 0xFA00u) == 0xF000u) {
            return executeModifiedImmediate(hw1, hw2);
        }
        if ((hw1 & 0xFA00u) == 0xF200u) {
            return executePlainImmediate(hw1, hw2);
        }
        undefined32(hw1, hw2);
        return false;
    }
    if ((hw1 & 0xFE00u) == 0xFA00u) {
        if ((hw1 & 0xFF00u) == 0xFA00u) {
            return executeRegisterDataProcessing(hw1, hw2);
        }
        return executeMultiplyDivide(hw1, hw2);
    }
    undefined32(hw1, hw2);
    return false;
}

bool ArmCpu::executeShiftedRegister(uint16_t hw1, uint16_t hw2)
{
    if ((hw2 & 0x8000u) != 0u) {
        undefined32(hw1, hw2);
        return false;
    }
    const uint32_t op = (hw1 >> 5) & 0xFu;
    const bool setFlags = ((hw1 >> 4) & 1u) != 0u;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rd = (hw2 >> 8) & 0xFu;
    const uint32_t imm5 = (((hw2 >> 12) & 7u) << 2) | ((hw2 >> 6) & 3u);
    const uint32_t type = (hw2 >> 4) & 3u;
    const uint32_t rm = hw2 & 0xFu;

    const uint32_t value = readReg(rm);
    const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
    uint32_t operand2 = 0u;
    bool carryOut = false;
    switch (type) {
    case 0u:
        applyLsl(value, imm5, carryIn, operand2, carryOut);
        break;
    case 1u:
        applyLsr(value, imm5 == 0u ? 32u : imm5, carryIn, operand2, carryOut);
        break;
    case 2u:
        applyAsr(value, imm5 == 0u ? 32u : imm5, carryIn, operand2, carryOut);
        break;
    default:
        applyRorImmediate(value, imm5, carryIn, operand2, carryOut);
        break;
    }
    const uint32_t rnValue = readAluOperand(rn, op);
    return executeDataProcessing(op, rnValue, operand2, rd, setFlags, carryOut ? 1u : 0u);
}

bool ArmCpu::executeModifiedImmediate(uint16_t hw1, uint16_t hw2)
{
    if ((hw2 & 0x8000u) != 0u) {
        undefined32(hw1, hw2);
        return false;
    }
    const uint32_t op = (hw1 >> 5) & 0xFu;
    const bool setFlags = ((hw1 >> 4) & 1u) != 0u;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rd = (hw2 >> 8) & 0xFu;
    const uint32_t i = (hw1 >> 10) & 1u;
    const uint32_t imm3 = (hw2 >> 12) & 7u;
    const uint32_t imm8 = hw2 & 0xFFu;
    const uint32_t imm12 = (i << 11) | (imm3 << 8) | imm8;

    const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
    bool carryOut = false;
    const uint32_t operand2 = expandModifiedImmediate(imm12, carryIn, carryOut);
    const uint32_t rnValue = readAluOperand(rn, op);
    return executeDataProcessing(op, rnValue, operand2, rd, setFlags, carryOut ? 1u : 0u);
}

bool ArmCpu::executePlainImmediate(uint16_t hw1, uint16_t hw2)
{
    if ((hw2 & 0x8000u) != 0u) {
        undefined32(hw1, hw2);
        return false;
    }
    const uint32_t op = (hw1 >> 4) & 0x1Fu;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rd = (hw2 >> 8) & 0xFu;
    const uint32_t i = (hw1 >> 10) & 1u;
    const uint32_t imm3 = (hw2 >> 12) & 7u;
    const uint32_t imm8 = hw2 & 0xFFu;
    const uint32_t imm12 = (i << 11) | (imm3 << 8) | imm8;

    switch (op) {
    case 0x00u: { // ADDW (ADR when Rn is PC)
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t base = (rn == 15u) ? align4(instrPc_ + 4u) : readReg(rn);
        writeReg(rd, base + imm12);
        return true;
    }
    case 0x0Au: { // SUBW (negative ADR when Rn is PC)
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t base = (rn == 15u) ? align4(instrPc_ + 4u) : readReg(rn);
        writeReg(rd, base - imm12);
        return true;
    }
    case 0x04u: { // MOVW
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t imm16 = ((hw1 & 0xFu) << 12) | (i << 11) | (imm3 << 8) | imm8;
        writeReg(rd, imm16);
        return true;
    }
    case 0x0Cu: { // MOVT
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t imm16 = ((hw1 & 0xFu) << 12) | (i << 11) | (imm3 << 8) | imm8;
        writeReg(rd, (readReg(rd) & 0xFFFFu) | (imm16 << 16));
        return true;
    }
    case 0x14u:
    case 0x1Cu: { // SBFX / UBFX
        if (rd == 15u || rn == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t lsb = (imm3 << 2) | ((hw2 >> 6) & 3u);
        const uint32_t width = (imm8 & 0x1Fu) + 1u;
        const uint32_t value = readReg(rn) >> lsb;
        uint32_t result = 0u;
        if (op == 0x14u) {
            result = signExtend(value, width);
        } else {
            result = (width >= 32u) ? value : (value & ((1u << width) - 1u));
        }
        writeReg(rd, result);
        return true;
    }
    case 0x16u: { // BFI / BFC
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t lsb = (imm3 << 2) | ((hw2 >> 6) & 3u);
        const uint32_t msb = imm8 & 0x1Fu;
        if (msb < lsb) {
            fault(QStringLiteral("BFI/BFC with msb < lsb at %1").arg(hex32(instrPc_)));
            return false;
        }
        const uint32_t width = msb - lsb + 1u;
        const uint32_t mask = (width >= 32u) ? 0xFFFFFFFFu : (((1u << width) - 1u) << lsb);
        uint32_t value = readReg(rd) & ~mask;
        if (rn != 15u) {
            value |= (readReg(rn) << lsb) & mask;
        }
        writeReg(rd, value);
        return true;
    }
    case 0x10u:
    case 0x12u:
    case 0x18u:
    case 0x1Au: { // SSAT / USAT
        if (rd == 15u || rn == 15u) {
            undefined32(hw1, hw2);
            return false;
        }
        const bool unsignedSat = (op & 0x08u) != 0u;
        const bool asr = (op & 0x02u) != 0u;
        const uint32_t satImm = imm8 & 0x1Fu;
        const uint32_t shift = (imm3 << 2) | ((hw2 >> 6) & 3u);
        uint32_t shifted = readReg(rn);
        if (shift != 0u) {
            shifted = asr ? arithmeticShiftRight(shifted, shift) : (shifted << shift);
        }
        const int64_t input = static_cast<int32_t>(shifted);
        int64_t result = input;
        if (unsignedSat) {
            const int64_t high = static_cast<int64_t>((uint64_t(1) << satImm) - 1u);
            if (result < 0) {
                result = 0;
            } else if (result > high) {
                result = high;
            }
        } else {
            const int64_t low = -(int64_t(1) << satImm);
            const int64_t high = (int64_t(1) << satImm) - 1;
            if (result < low) {
                result = low;
            } else if (result > high) {
                result = high;
            }
        }
        writeReg(rd, static_cast<uint32_t>(static_cast<int32_t>(result)));
        return true;
    }
    default:
        undefined32(hw1, hw2);
        return false;
    }
}

bool ArmCpu::executeRegisterDataProcessing(uint16_t hw1, uint16_t hw2)
{
    if ((hw2 & 0xF000u) != 0xF000u) {
        undefined32(hw1, hw2);
        return false;
    }
    const uint32_t op1 = (hw1 >> 4) & 0xFu;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rd = (hw2 >> 8) & 0xFu;
    const uint32_t op2 = (hw2 >> 4) & 0xFu;
    const uint32_t rm = hw2 & 0xFu;
    if (rd == 15u) {
        undefined32(hw1, hw2);
        return false;
    }
    const uint32_t value = readReg(rm);
    const uint32_t carryIn = (xpsr_ & kFlagC) ? 1u : 0u;
    uint32_t result = 0u;
    bool carryOut = false;

    // Register-controlled shifts.
    if (op2 == 0u && (op1 == 0u || op1 == 2u || op1 == 4u || op1 == 6u)) {
        const uint32_t source = readReg(rn);
        const uint32_t amount = value & 0xFFu;
        switch (op1) {
        case 0u:
            applyLsl(source, amount, carryIn, result, carryOut);
            break;
        case 2u:
            applyLsr(source, amount, carryIn, result, carryOut);
            break;
        case 4u:
            applyAsr(source, amount, carryIn, result, carryOut);
            break;
        default:
            applyRorRegister(source, amount, carryIn, result, carryOut);
            break;
        }
        writeReg(rd, result);
        return true;
    }

    // Sign/zero extend.
    if (op2 == 8u && (op1 == 0u || op1 == 1u || op1 == 4u || op1 == 5u)) {
        switch (op1) {
        case 0u:
            writeReg(rd, signExtend(value, 16u)); // SXTH
            break;
        case 1u:
            writeReg(rd, value & 0xFFFFu); // UXTH
            break;
        case 4u:
            writeReg(rd, signExtend(value, 8u)); // SXTB
            break;
        default:
            writeReg(rd, value & 0xFFu); // UXTB
            break;
        }
        return true;
    }

    // Byte and bit reversal, count leading zeros.
    if (op1 == 9u) {
        switch (op2) {
        case 8u:
            writeReg(rd, swapBytes32(value));
            return true;
        case 9u:
            writeReg(rd, swapBytes16(value));
            return true;
        case 0xAu:
            writeReg(rd, bitReverse32(value));
            return true;
        case 0xBu:
            writeReg(rd, signExtend(((value & 0xFFu) << 8) | ((value >> 8) & 0xFFu), 16u));
            return true;
        default:
            break;
        }
    }
    if (op1 == 0xBu && op2 == 8u) {
        writeReg(rd, countLeadingZeros(value));
        return true;
    }
    undefined32(hw1, hw2);
    return false;
}

bool ArmCpu::executeMultiplyDivide(uint16_t hw1, uint16_t hw2)
{
    const uint32_t op = (hw1 >> 4) & 0xFu;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rdLow = hw2 & 0xFu;
    const uint32_t rd = (hw2 >> 8) & 0xFu;
    const uint32_t ra = (hw2 >> 12) & 0xFu;
    const uint32_t lowOp = (hw2 >> 4) & 0xFu;

    if (op == 0u) {
        // MUL.W / MLA / MLS.
        if (rd >= 13u || rn >= 13u || rdLow >= 13u || (ra != 15u && ra >= 13u)) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t product = readReg(rn) * readReg(rdLow);
        if (lowOp == 0u) {
            if (ra == 15u) {
                writeReg(rd, product);
            } else {
                writeReg(rd, product + readReg(ra));
            }
            return true;
        }
        if (lowOp == 1u && ra != 15u) {
            writeReg(rd, readReg(ra) - product);
            return true;
        }
        undefined32(hw1, hw2);
        return false;
    }

    if (op == 8u || op == 0xAu || op == 0xCu || op == 0xEu) {
        // SMULL / UMULL / SMLAL / UMLAL.
        if ((hw2 & 0x00F0u) != 0u || rn == 15u || rdLow == 15u || rd == 15u || ra == 15u
            || rdLow == 13u || rd == 13u || ra == 13u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t rdLo = ra;
        const uint32_t rdHi = rd;
        const uint64_t product = (op == 0xAu || op == 0xEu)
            ? (static_cast<uint64_t>(readReg(rn)) * static_cast<uint64_t>(readReg(rdLow)))
            : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(readReg(rn)))
                                    * static_cast<int64_t>(static_cast<int32_t>(readReg(rdLow))));
        const uint64_t accumulator = (static_cast<uint64_t>(readReg(rdHi)) << 32) | readReg(rdLo);
        const uint64_t result = (op == 0xCu || op == 0xEu) ? (accumulator + product) : product;
        writeReg(rdLo, static_cast<uint32_t>(result));
        writeReg(rdHi, static_cast<uint32_t>(result >> 32));
        return true;
    }

    if (op == 9u || op == 0xBu) {
        // SDIV / UDIV.
        if ((hw2 & 0xF0F0u) != 0xF0F0u || rn == 15u || rdLow == 15u || rd == 15u || rd == 13u
            || rdLow == 13u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t dividend = readReg(rn);
        const uint32_t divisor = readReg(rdLow);
        uint32_t result = 0u;
        if (divisor != 0u) {
            if (op == 9u) {
                int64_t quotient = static_cast<int64_t>(static_cast<int32_t>(dividend))
                    / static_cast<int64_t>(static_cast<int32_t>(divisor));
                if (quotient > 2147483647LL) {
                    quotient = 2147483647LL;
                } else if (quotient < -2147483648LL) {
                    quotient = -2147483648LL;
                }
                result = static_cast<uint32_t>(static_cast<int32_t>(quotient));
            } else {
                result = dividend / divisor;
            }
        }
        writeReg(rd, result);
        return true;
    }

    undefined32(hw1, hw2);
    return false;
}

bool ArmCpu::executeLoadStoreMultiple(uint16_t hw1, uint16_t hw2)
{
    const bool isLoad = ((hw1 >> 4) & 1u) != 0u;
    const bool writeback = ((hw1 >> 5) & 1u) != 0u;
    const bool decrementBefore = ((hw1 >> 8) & 1u) != 0u;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t regs = hw2;

    if (rn == 15u || regs == 0u) {
        fault(QStringLiteral("invalid LDM/STM encoding %1%2 at %3")
                  .arg(hex16(hw1), hex16(hw2), hex32(instrPc_)));
        return false;
    }
    if (!isLoad && (regs & 0x8000u) != 0u) {
        fault(QStringLiteral("STM with PC in the register list at %1").arg(hex32(instrPc_)));
        return false;
    }
    const uint32_t count = popcount32(regs);
    const uint32_t bytes = count * 4u;
    const uint32_t base = readReg(rn);
    if ((base & 3u) != 0u) {
        fault(QStringLiteral("unaligned LDM/STM base %1 at %2").arg(hex32(base), hex32(instrPc_)));
        return false;
    }
    if (decrementBefore && base < bytes) {
        fault(QStringLiteral("LDM/STM at %1 underflows address %2").arg(hex32(instrPc_), hex32(base)));
        return false;
    }
    const uint32_t start = decrementBefore ? (base - bytes) : base;
    if (start > 0xFFFFFFFFu - (bytes - 1u)) {
        fault(QStringLiteral("LDM/STM at %1 accesses beyond the address space").arg(hex32(instrPc_)));
        return false;
    }

    if (isLoad) {
        uint32_t values[16] = {};
        uint32_t address = start;
        for (uint32_t index = 0; index < 16u; ++index) {
            if ((regs & (1u << index)) != 0u) {
                values[index] = readWord(address);
                address += 4u;
            }
        }
        bool loadedPc = false;
        uint32_t newPc = 0u;
        for (uint32_t index = 0; index < 16u; ++index) {
            if ((regs & (1u << index)) == 0u) {
                continue;
            }
            if (index == 15u) {
                loadedPc = true;
                newPc = values[index] & kPcMask;
            } else if (index == 13u) {
                sp_ = values[index];
            } else if (index == 14u) {
                lr_ = values[index];
            } else {
                r_[index] = values[index];
            }
        }
        if (writeback && (regs & (1u << rn)) == 0u) {
            writeReg(rn, decrementBefore ? start : (base + bytes));
        }
        if (loadedPc) {
            nextPc_ = newPc;
            endItBlock_ = true;
        }
    } else {
        uint32_t address = start;
        for (uint32_t index = 0; index < 16u; ++index) {
            if ((regs & (1u << index)) != 0u) {
                writeWord(address, index == 15u ? 0u : readReg(index));
                address += 4u;
            }
        }
        if (writeback) {
            writeReg(rn, decrementBefore ? start : (base + bytes));
        }
    }
    loadStore_ = true;
    return true;
}

bool ArmCpu::executeDualOrExclusive(uint16_t hw1, uint16_t hw2)
{
    const bool load = ((hw1 >> 4) & 1u) != 0u;
    const bool writeback = ((hw1 >> 5) & 1u) != 0u;
    const bool add = ((hw1 >> 7) & 1u) != 0u;
    const bool preIndex = ((hw1 >> 8) & 1u) != 0u;
    const uint32_t rn = hw1 & 0xFu;

    if (!preIndex && !writeback) {
        // LDREX/STREX and TBB/TBH live in the same corner of the encoding
        // space; firmware in this project does not use them.
        fault(QStringLiteral("unsupported Thumb-2 exclusive or table-branch instruction %1%2 at %3")
                  .arg(hex16(hw1), hex16(hw2), hex32(instrPc_)));
        return false;
    }
    const uint32_t rt = (hw2 >> 12) & 0xFu;
    const uint32_t rt2 = (hw2 >> 8) & 0xFu;
    const uint32_t offset = (hw2 & 0xFFu) * 4u;
    if (rt >= 13u || rt2 >= 13u || rt == rt2) {
        fault(QStringLiteral("invalid register pair in LDRD/STRD at %1").arg(hex32(instrPc_)));
        return false;
    }

    bool literal = false;
    uint32_t base = 0u;
    if (rn == 15u) {
        if (!(load && preIndex && !writeback)) {
            undefined32(hw1, hw2);
            return false;
        }
        literal = true;
        base = align4(instrPc_ + 4u);
    } else {
        base = readReg(rn);
    }

    uint32_t address = 0u;
    uint32_t writebackValue = 0u;
    if (preIndex) {
        address = add ? (base + offset) : (base - offset);
        writebackValue = address;
    } else {
        address = base;
        writebackValue = add ? (base + offset) : (base - offset);
    }
    if ((address & 3u) != 0u) {
        fault(QStringLiteral("unaligned LDRD/STRD address %1 at %2").arg(hex32(address), hex32(instrPc_)));
        return false;
    }
    if (address > 0xFFFFFFFFu - 4u) {
        fault(QStringLiteral("LDRD/STRD at %1 accesses beyond the address space").arg(hex32(instrPc_)));
        return false;
    }
    if (load) {
        const uint32_t first = readWord(address);
        const uint32_t second = readWord(address + 4u);
        writeReg(rt, first);
        writeReg(rt2, second);
        if (writeback && !literal) {
            writeReg(rn, writebackValue);
        }
    } else {
        writeWord(address, readReg(rt));
        writeWord(address + 4u, readReg(rt2));
        if (writeback) {
            writeReg(rn, writebackValue);
        }
    }
    loadStore_ = true;
    return true;
}

void ArmCpu::loadSingleValue(uint32_t kind, bool sign, uint32_t rt, uint32_t address)
{
    switch (kind) {
    case 1u:
        writeReg(rt, sign ? signExtend(readByte(address), 8u) : static_cast<uint32_t>(readByte(address)));
        break;
    case 3u:
        writeReg(rt, sign ? signExtend(readHalf(address), 16u) : static_cast<uint32_t>(readHalf(address)));
        break;
    default:
        writeReg(rt, readWord(address));
        break;
    }
}

bool ArmCpu::executeLoadStoreSingle(uint16_t hw1, uint16_t hw2)
{
    const bool sign = ((hw1 >> 8) & 1u) != 0u;
    const uint32_t kind = (hw1 >> 4) & 7u;
    const bool marker = ((hw1 >> 7) & 1u) != 0u;
    const uint32_t rn = hw1 & 0xFu;
    const uint32_t rt = (hw2 >> 12) & 0xFu;

    const bool isByte = (kind == 0u || kind == 1u);
    const bool isHalf = (kind == 2u || kind == 3u);
    const bool isWord = (kind == 4u || kind == 5u);
    const bool isLoad = (kind == 1u || kind == 3u || kind == 5u);
    const bool isStore = (kind == 0u || kind == 2u || kind == 4u);
    if (!isByte && !isHalf && !isWord) {
        undefined32(hw1, hw2);
        return false;
    }
    if (sign && !(isLoad && (isByte || isHalf))) {
        undefined32(hw1, hw2);
        return false;
    }

    if (rn == 15u) {
        // Literal load (or PLD hint). hw1 bit 7 is the add/subtract flag.
        if (!isLoad) {
            undefined32(hw1, hw2);
            return false;
        }
        if (rt == 15u) {
            return true; // PLD
        }
        const uint32_t imm12 = hw2 & 0xFFFu;
        const uint32_t base = align4(instrPc_ + 4u);
        const uint32_t address = marker ? (base + imm12) : (base - imm12);
        loadSingleValue(kind, sign, rt, address);
        loadStore_ = true;
        return true;
    }

    uint32_t address = 0u;
    uint32_t writebackAddress = 0u;
    bool doWriteback = false;
    if (marker) {
        // T3: 12-bit positive offset.
        address = readReg(rn) + (hw2 & 0xFFFu);
    } else if ((hw2 & 0x0800u) != 0u) {
        // T4: 8-bit offset with pre/post indexing and optional writeback.
        const bool pre = ((hw2 >> 10) & 1u) != 0u;
        const bool up = ((hw2 >> 9) & 1u) != 0u;
        const bool writeback = ((hw2 >> 8) & 1u) != 0u;
        if (!pre && !writeback) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t imm8 = hw2 & 0xFFu;
        const uint32_t base = readReg(rn);
        const uint32_t offsetAddress = up ? (base + imm8) : (base - imm8);
        address = pre ? offsetAddress : base;
        writebackAddress = offsetAddress;
        doWriteback = writeback;
    } else {
        // T2: register offset with an optional LSL #0..#3.
        if ((hw2 & 0x0FC0u) != 0u) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t shift = (hw2 >> 4) & 3u;
        const uint32_t rm = hw2 & 0xFu;
        address = readReg(rn) + (readReg(rm) << shift);
    }

    if (rt == 15u) {
        if (!isLoad || doWriteback) {
            undefined32(hw1, hw2);
            return false;
        }
        return true; // PLD
    }
    if (isStore) {
        const uint32_t value = readReg(rt);
        if (isWord) {
            writeWord(address, value);
        } else if (isHalf) {
            writeHalf(address, static_cast<uint16_t>(value));
        } else {
            writeByte(address, static_cast<uint8_t>(value));
        }
    } else {
        loadSingleValue(kind, sign, rt, address);
    }
    if (doWriteback) {
        writeReg(rn, writebackAddress);
    }
    loadStore_ = true;
    return true;
}

bool ArmCpu::executeSystem(uint16_t hw1, uint16_t hw2)
{
    // MRS: 1111 0011 1110 1111 | 1000 Rd sysm.
    if (hw1 == 0xF3EFu && (hw2 & 0xF000u) == 0x8000u) {
        const uint32_t rd = (hw2 >> 8) & 0xFu;
        const uint32_t sysm = hw2 & 0xFFu;
        if (rd == 15u) {
            undefined32(hw1, hw2);
            return true;
        }
        uint32_t value = 0u;
        switch (sysm) {
        case 0x00u: // APSR
        case 0x01u: // IAPSR
            value = xpsr_ & 0xF8000000u;
            break;
        case 0x02u: // EAPSR
            value = xpsr_ & 0xF9000000u;
            break;
        case 0x03u: // XPSR
            value = xpsr_;
            break;
        case 0x05u: // IPSR: zero outside exceptions.
            value = 0u;
            break;
        case 0x06u: // EPSR
        case 0x07u: // IEPSR
            value = xpsr_ & kThumbBit;
            break;
        case 0x08u:
            value = sp_;
            break;
        case 0x09u:
            value = psp_;
            break;
        case 0x10u:
            value = primask_;
            break;
        case 0x11u:
        case 0x12u:
            value = basepri_;
            break;
        case 0x13u:
            value = faultmask_;
            break;
        case 0x14u:
            value = control_;
            break;
        default:
            value = 0u;
            break;
        }
        writeReg(rd, value);
        return true;
    }

    // MSR: 1111 0011 1000 Rn | 1000 mask 00 sysm.
    if ((hw1 & 0xFFF0u) == 0xF380u && (hw2 & 0xF000u) == 0x8000u && (hw2 & 0x0300u) == 0u) {
        const uint32_t rn = hw1 & 0xFu;
        const uint32_t sysm = hw2 & 0xFFu;
        const uint32_t mask = (hw2 >> 10) & 3u;
        const uint32_t value = readReg(rn);
        switch (sysm) {
        case 0x00u:
        case 0x01u:
        case 0x02u:
        case 0x03u:
            if ((mask & 2u) != 0u) {
                xpsr_ = (xpsr_ & ~0xF0000000u) | (value & 0xF0000000u);
            }
            break;
        case 0x08u:
            sp_ = value & ~3u;
            break;
        case 0x09u:
            psp_ = value & ~3u;
            break;
        case 0x10u:
            primask_ = value & 1u;
            break;
        case 0x11u:
        case 0x12u:
            basepri_ = value & 0xFFu;
            break;
        case 0x13u:
            faultmask_ = value & 1u;
            break;
        case 0x14u:
            control_ = value & 3u;
            break;
        default:
            break;
        }
        return true;
    }

    // Hints (NOP.W and friends).
    if (hw1 == 0xF3AFu && (hw2 & 0xFFF0u) == 0x8000u) {
        return true;
    }

    // Memory barriers and CLREX: architecturally no-ops in a single-core model.
    if (hw1 == 0xF3BFu && (hw2 & 0xFF00u) == 0x8F00u) {
        const uint32_t op = (hw2 >> 4) & 0xFu;
        if (op == 2u || op == 4u || op == 5u || op == 6u) {
            return true;
        }
        fault(QStringLiteral("unsupported Thumb-2 barrier instruction %1%2 at %3")
                  .arg(hex16(hw1), hex16(hw2), hex32(instrPc_)));
        return true;
    }
    return false;
}

bool ArmCpu::executeBranch32(uint16_t hw1, uint16_t hw2)
{
    if (executeSystem(hw1, hw2)) {
        return !faulted_;
    }

    const uint32_t top = (hw2 >> 14) & 3u;
    const bool bit12 = ((hw2 >> 12) & 1u) != 0u;
    const uint32_t s = (hw1 >> 10) & 1u;
    const uint32_t j1 = (hw2 >> 13) & 1u;
    const uint32_t j2 = (hw2 >> 11) & 1u;
    const uint32_t imm11 = hw2 & 0x7FFu;

    if (top == 2u && !bit12) {
        // Conditional branch B<cond>.W.
        const uint32_t cond = (hw1 >> 6) & 0xFu;
        if (cond >= 0xEu) {
            undefined32(hw1, hw2);
            return false;
        }
        const uint32_t imm6 = hw1 & 0x3Fu;
        const uint32_t offset = signExtend((s << 20) | (j2 << 19) | (j1 << 18) | (imm6 << 12) | (imm11 << 1), 21u);
        if (conditionPassed(cond)) {
            branchTo(instrPc_ + 4u + offset);
        }
        return true;
    }

    if (top == 2u && bit12) {
        // Unconditional B.W.
        const uint32_t imm10 = hw1 & 0x3FFu;
        const uint32_t i1 = (~(j1 ^ s)) & 1u;
        const uint32_t i2 = (~(j2 ^ s)) & 1u;
        const uint32_t offset = signExtend((s << 24) | (i1 << 23) | (i2 << 22) | (imm10 << 12) | (imm11 << 1), 25u);
        branchTo(instrPc_ + 4u + offset);
        return true;
    }

    if (top == 3u && bit12) {
        // BL.
        const uint32_t imm10 = hw1 & 0x3FFu;
        const uint32_t i1 = (~(j1 ^ s)) & 1u;
        const uint32_t i2 = (~(j2 ^ s)) & 1u;
        const uint32_t offset = signExtend((s << 24) | (i1 << 23) | (i2 << 22) | (imm10 << 12) | (imm11 << 1), 25u);
        lr_ = (instrPc_ + 4u) | 1u;
        branchTo(instrPc_ + 4u + offset);
        return true;
    }

    undefined32(hw1, hw2);
    return false;
}

} // namespace swmcu::sim
