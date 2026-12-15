// SPDX-License-Identifier: MIT
#include "cpu_avr.h"

#include <QtGlobal>

namespace swmcu::sim {

namespace {
constexpr uint16_t kIoBase = 0x0020;
constexpr uint16_t kAddrRampz = 0x005B;
constexpr uint16_t kAddrEind = 0x005C;
constexpr uint16_t kAddrSpl = 0x005D;
constexpr uint16_t kAddrSph = 0x005E;
constexpr uint16_t kAddrSreg = 0x005F;
constexpr uint16_t kSpMask = 0x0FFF; // 12-bit stack pointer on ATmega328P
} // namespace

QString AvrCpu::architecture() const
{
    return QStringLiteral("avr");
}

QString AvrCpu::coreName() const
{
    return QStringLiteral("ATmega328P (AVR)");
}

uint32_t AvrCpu::pc() const
{
    return pc_ * 2u;
}

uint64_t AvrCpu::cycles() const
{
    return cycles_;
}

bool AvrCpu::halted() const
{
    return halted_;
}

bool AvrCpu::faulted() const
{
    return faulted_;
}

QString AvrCpu::faultMessage() const
{
    return fault_message_;
}

QVariantMap AvrCpu::debugState() const
{
    QVariantMap state;
    for (int i = 0; i < 32; ++i)
        state.insert(QStringLiteral("r%1").arg(i), static_cast<uint>(r_[static_cast<size_t>(i)]));
    state.insert(QStringLiteral("sp"), static_cast<uint>(sp_));
    state.insert(QStringLiteral("sreg"), static_cast<uint>(sreg_));
    state.insert(QStringLiteral("pc"), static_cast<uint>(pc_ * 2u));
    state.insert(QStringLiteral("cycles"), QVariant(static_cast<qulonglong>(cycles_)));
    state.insert(QStringLiteral("halted"), halted_);
    state.insert(QStringLiteral("faulted"), faulted_);
    state.insert(QStringLiteral("fault_message"), fault_message_);
    return state;
}

void AvrCpu::reset(Bus& bus)
{
    bus_ = &bus;
    r_.fill(0);
    sp_ = kRamEnd;
    sreg_ = 0;
    rampz_ = 0;
    eind_ = 0;
    pc_ = 0;
    cycles_ = 0;
    halted_ = false;
    faulted_ = false;
    fault_message_.clear();

    if (!instructionAddressAllowed(0)) {
        fail(QStringLiteral("Reset vector 0x0000 is not executable program memory"));
    }
}

uint64_t AvrCpu::run(uint64_t maxCycles)
{
    if (bus_ == nullptr) {
        if (!faulted_)
            fail(QStringLiteral("AVR core is not attached to a bus; call reset() first"));
        return 0;
    }
    if (halted_ || faulted_ || maxCycles == 0)
        return 0;

    const uint64_t start = cycles_;
    while ((cycles_ - start) < maxCycles) {
        if (halted_ || faulted_)
            break;
        stepOne();
        if (halted_) {
            // SLEEP/BREAK stop the core; advance simulated time to the end of
            // the requested window so peripherals still see elapsed cycles.
            const uint64_t used = cycles_ - start;
            if (used < maxCycles)
                cycles_ += maxCycles - used;
            break;
        }
    }
    return cycles_ - start;
}

void AvrCpu::stepOne()
{
    const uint32_t op_word_pc = pc_;
    uint16_t op = 0;
    if (!fetchWord(op_word_pc, op))
        return;

    pc_ = op_word_pc + 1u;
    const uint32_t used = execute(op, op_word_pc);
    if (faulted_) {
        // The faulting instruction is not retired and is not charged.
        pc_ = op_word_pc;
        return;
    }
    cycles_ += used;
}

// ---------------------------------------------------------------------------
// Fetches and fault helpers
// ---------------------------------------------------------------------------

void AvrCpu::fail(const QString& message)
{
    fault_message_ = message;
    faulted_ = true;
}

bool AvrCpu::instructionAddressAllowed(uint32_t word_pc) const
{
    if (bus_ == nullptr || word_pc >= kFlashWords)
        return false;
    return bus_->isExecutable(word_pc * 2u);
}

bool AvrCpu::fetchWord(uint32_t word_pc, uint16_t& out)
{
    if (word_pc >= kFlashWords) {
        fail(QStringLiteral("Program counter 0x%1 is outside the 32 KiB flash")
                 .arg(static_cast<qulonglong>(word_pc) * 2u, 0, 16));
        return false;
    }
    if (!bus_->isExecutable(word_pc * 2u)) {
        fail(QStringLiteral("No executable program memory at PC 0x%1")
                 .arg(static_cast<qulonglong>(word_pc) * 2u, 4, 16, QLatin1Char('0')));
        return false;
    }
    out = bus_->readProgram16(word_pc * 2u);
    return true;
}

uint16_t AvrCpu::peekWord(uint32_t word_pc) const
{
    if (bus_ == nullptr || word_pc >= kFlashWords || !bus_->isExecutable(word_pc * 2u))
        return 0;
    return bus_->readProgram16(word_pc * 2u);
}

bool AvrCpu::isTwoWordInstruction(uint16_t op)
{
    // LDS, STS, JMP, CALL are the only 32-bit instructions on the ATmega328P.
    return ((op & 0xFE0Fu) == 0x9000u) || ((op & 0xFE0Fu) == 0x9200u)
        || ((op & 0xFE0Eu) == 0x940Cu) || ((op & 0xFE0Eu) == 0x940Eu);
}

int32_t AvrCpu::signExtend(uint32_t value, int bits)
{
    const uint32_t sign_bit = 1u << (bits - 1);
    const uint32_t mask = (1u << bits) - 1u;
    value &= mask;
    if (value & sign_bit)
        return static_cast<int32_t>(value | ~mask);
    return static_cast<int32_t>(value);
}

int32_t AvrCpu::relativeOffset(uint16_t op, int bits)
{
    return signExtend(static_cast<uint32_t>(op) & ((1u << bits) - 1u), bits);
}

uint16_t AvrCpu::displacement(uint16_t op)
{
    // LDD/STD: q5 at bit 13, q4:q3 at bits 11:10, q2:q0 at bits 2:0.
    return static_cast<uint16_t>((op & 0x0007u) | ((op & 0x0C00u) >> 7) | ((op & 0x2000u) >> 8));
}

bool AvrCpu::checkTarget(uint32_t word_target, const char* what)
{
    if (word_target >= kFlashWords) {
        fail(QStringLiteral("%1 target 0x%2 is outside the 32 KiB flash")
                 .arg(QLatin1String(what))
                 .arg(static_cast<qulonglong>(word_target) * 2u, 0, 16));
        return false;
    }
    return true;
}

bool AvrCpu::relativeTarget(uint32_t op_word_pc, int32_t offset, uint32_t& target)
{
    const int64_t t = static_cast<int64_t>(op_word_pc) + 1 + offset;
    if (t < 0 || t >= static_cast<int64_t>(kFlashWords)) {
        fail(QStringLiteral("Branch target (word offset %1) is outside the 32 KiB flash").arg(offset));
        return false;
    }
    target = static_cast<uint32_t>(t);
    return true;
}

uint32_t AvrCpu::skipNext()
{
    // Called with pc_ pointing at the instruction following the skip opcode.
    if (isTwoWordInstruction(peekWord(pc_))) {
        pc_ += 2u;
        return 3;
    }
    pc_ += 1u;
    return 2;
}

bool AvrCpu::readFlashByte(uint32_t byte_address, uint8_t& out)
{
    if (byte_address >= kFlashBytes) {
        fail(QStringLiteral("Program memory read at 0x%1 is outside the 32 KiB flash")
                 .arg(static_cast<qulonglong>(byte_address), 0, 16));
        return false;
    }
    out = bus_->readProgram8(byte_address);
    return true;
}

uint32_t AvrCpu::flashByteAddress(uint16_t z, bool extended) const
{
    // LPM uses Z as a byte address; ELPM prepends RAMPZ.
    if (!extended)
        return static_cast<uint32_t>(z);
    return (static_cast<uint32_t>(rampz_) << 16) | static_cast<uint32_t>(z);
}

// ---------------------------------------------------------------------------
// Data space
// ---------------------------------------------------------------------------

uint8_t AvrCpu::dataRead8(uint16_t addr)
{
    if (addr < 0x20u)
        return r_[addr];
    switch (addr) {
    case kAddrRampz:
        return rampz_;
    case kAddrEind:
        return eind_;
    case kAddrSpl:
        return static_cast<uint8_t>(sp_ & 0xFFu);
    case kAddrSph:
        return static_cast<uint8_t>((sp_ >> 8) & 0x0Fu);
    case kAddrSreg:
        return sreg_;
    default:
        return bus_->read8(addr, cycles_);
    }
}

void AvrCpu::dataWrite8(uint16_t addr, uint8_t value)
{
    if (addr < 0x20u) {
        r_[addr] = value;
        return;
    }
    switch (addr) {
    case kAddrRampz:
        rampz_ = value;
        return;
    case kAddrEind:
        eind_ = value;
        return;
    case kAddrSpl:
        sp_ = static_cast<uint16_t>((sp_ & 0x0F00u) | value);
        return;
    case kAddrSph:
        sp_ = static_cast<uint16_t>((sp_ & 0x00FFu) | (static_cast<uint16_t>(value & 0x0Fu) << 8));
        return;
    case kAddrSreg:
        sreg_ = value;
        return;
    default:
        bus_->write8(addr, value, cycles_);
        return;
    }
}

uint16_t AvrCpu::regPair(int low) const
{
    return static_cast<uint16_t>(r_[static_cast<size_t>(low)]
                                 | (static_cast<uint16_t>(r_[static_cast<size_t>(low + 1)]) << 8));
}

void AvrCpu::setRegPair(int low, uint16_t value)
{
    r_[static_cast<size_t>(low)] = static_cast<uint8_t>(value & 0xFFu);
    r_[static_cast<size_t>(low + 1)] = static_cast<uint8_t>(value >> 8);
}

// ---------------------------------------------------------------------------
// Stack
// ---------------------------------------------------------------------------

void AvrCpu::pushByte(uint8_t value)
{
    dataWrite8(sp_, value); // post-decrement: store at SP, then SP--
    sp_ = static_cast<uint16_t>((sp_ - 1u) & kSpMask);
}

uint8_t AvrCpu::popByte()
{
    sp_ = static_cast<uint16_t>((sp_ + 1u) & kSpMask); // pre-increment: SP++, then load
    return dataRead8(sp_);
}

void AvrCpu::pushReturn(uint16_t word_address)
{
    // AVR pushes the return address least significant byte first (higher
    // address), so with the post-decrement stack the byte order is big-endian
    // in memory: high byte at the lower address.
    pushByte(static_cast<uint8_t>(word_address & 0xFFu));
    pushByte(static_cast<uint8_t>(word_address >> 8));
}

uint16_t AvrCpu::popReturn()
{
    const uint8_t hi = popByte();
    const uint8_t lo = popByte();
    return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

// ---------------------------------------------------------------------------
// Flags and ALU
// ---------------------------------------------------------------------------

void AvrCpu::setFlag(uint8_t mask, bool on)
{
    if (on)
        sreg_ |= mask;
    else
        sreg_ = static_cast<uint8_t>(sreg_ & ~mask);
}

void AvrCpu::setSregBit(int bit, bool on)
{
    setFlag(static_cast<uint8_t>(1u << bit), on);
}

uint8_t AvrCpu::aluAdd(uint8_t d, uint8_t r, bool carry_in)
{
    const unsigned sum = static_cast<unsigned>(d) + static_cast<unsigned>(r) + (carry_in ? 1u : 0u);
    const uint8_t res = static_cast<uint8_t>(sum & 0xFFu);
    const bool h = ((static_cast<unsigned>(d & 0x0Fu) + static_cast<unsigned>(r & 0x0Fu)
                     + (carry_in ? 1u : 0u))
                    > 0x0Fu);
    const bool v = (((d ^ res) & (r ^ res) & 0x80u) != 0);
    const bool c = (sum & 0x100u) != 0;
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagH | kFlagS | kFlagV | kFlagN | kFlagZ | kFlagC));
    setFlag(kFlagH, h);
    setFlag(kFlagV, v);
    setFlag(kFlagC, c);
    setFlag(kFlagN, (res & 0x80u) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
    return res;
}

uint8_t AvrCpu::aluSub(uint8_t d, uint8_t r, bool borrow_in, bool cumulative_z)
{
    const int diff = static_cast<int>(d) - static_cast<int>(r) - (borrow_in ? 1 : 0);
    const uint8_t res = static_cast<uint8_t>(diff & 0xFF);
    const bool previous_z = flag(kFlagZ);
    const bool h = (static_cast<int>(d & 0x0Fu) - static_cast<int>(r & 0x0Fu) - (borrow_in ? 1 : 0)) < 0;
    const bool v = (((d ^ r) & (d ^ res) & 0x80u) != 0);
    const bool c = diff < 0;
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagH | kFlagS | kFlagV | kFlagN | kFlagZ | kFlagC));
    setFlag(kFlagH, h);
    setFlag(kFlagV, v);
    setFlag(kFlagC, c);
    setFlag(kFlagN, (res & 0x80u) != 0);
    setFlag(kFlagZ, res == 0 && (!cumulative_z || previous_z));
    setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
    return res;
}

uint8_t AvrCpu::aluInc(uint8_t value)
{
    const uint8_t res = static_cast<uint8_t>(value + 1u);
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagS | kFlagV | kFlagN | kFlagZ));
    setFlag(kFlagV, value == 0x7Fu);
    setFlag(kFlagN, (res & 0x80u) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
    return res;
}

uint8_t AvrCpu::aluDec(uint8_t value)
{
    const uint8_t res = static_cast<uint8_t>(value - 1u);
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagS | kFlagV | kFlagN | kFlagZ));
    setFlag(kFlagV, value == 0x80u);
    setFlag(kFlagN, (res & 0x80u) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
    return res;
}

uint8_t AvrCpu::aluLogic(uint8_t result)
{
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagV | kFlagN | kFlagZ | kFlagS));
    setFlag(kFlagN, (result & 0x80u) != 0);
    setFlag(kFlagZ, result == 0);
    setFlag(kFlagS, flag(kFlagN));
    return result;
}

uint8_t AvrCpu::aluShiftRight(uint8_t value, bool arithmetic, bool use_carry)
{
    const bool old_carry = flag(kFlagC);
    const bool carry = (value & 0x01u) != 0;
    uint8_t res = static_cast<uint8_t>(value >> 1);
    if (arithmetic)
        res = static_cast<uint8_t>(res | (value & 0x80u));
    if (use_carry && old_carry)
        res = static_cast<uint8_t>(res | 0x80u);
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagS | kFlagV | kFlagN | kFlagZ | kFlagC));
    setFlag(kFlagC, carry);
    setFlag(kFlagN, (res & 0x80u) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagV, flag(kFlagN) != flag(kFlagC));
    setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
    return res;
}

void AvrCpu::aluMul(uint8_t a, uint8_t b, bool signed_a, bool signed_b, bool fractional)
{
    const int32_t va = signed_a ? static_cast<int32_t>(static_cast<int8_t>(a)) : static_cast<int32_t>(a);
    const int32_t vb = signed_b ? static_cast<int32_t>(static_cast<int8_t>(b)) : static_cast<int32_t>(b);
    const int32_t product = va * vb;
    uint16_t written = static_cast<uint16_t>(product & 0xFFFF);
    if (fractional)
        written = static_cast<uint16_t>((static_cast<uint32_t>(product) << 1) & 0xFFFFu);
    r_[0] = static_cast<uint8_t>(written & 0xFFu);
    r_[1] = static_cast<uint8_t>(written >> 8);
    // Z and C are updated; I, T, H, S, V, N are unaffected. C reflects bit 15
    // of the product before the optional fractional left shift.
    sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagZ | kFlagC));
    setFlag(kFlagZ, written == 0);
    setFlag(kFlagC, (product & 0x8000) != 0);
}

// ---------------------------------------------------------------------------
// Instruction execution
// ---------------------------------------------------------------------------

uint32_t AvrCpu::execute(uint16_t op, uint32_t op_word_pc)
{
    // --- 0x0000-0x03FF: NOP, MOVW, MULS, MULSU/FMUL family -----------------
    if (op == 0x0000u) // NOP
        return 1;

    if ((op & 0xFF00u) == 0x0100u) { // MOVW Rd, Rr
        const int d = 2 * ((op >> 4) & 0x0F);
        const int r = 2 * (op & 0x0F);
        setRegPair(d, regPair(r));
        return 1;
    }

    if ((op & 0xFF00u) == 0x0200u) { // MULS Rd, Rr (r16..r31)
        const int d = 16 + ((op >> 4) & 0x0F);
        const int r = 16 + (op & 0x0F);
        aluMul(reg(d), reg(r), true, true, false);
        return 2;
    }

    if ((op & 0xFF00u) == 0x0300u) { // MULSU / FMUL / FMULS / FMULSU
        const int d = 16 + ((op >> 4) & 0x07);
        const int r = 16 + (op & 0x07);
        const bool bit7 = (op & 0x0080u) != 0;
        const bool bit3 = (op & 0x0008u) != 0;
        // 00 = MULSU (signed x unsigned), 01 = FMUL (unsigned fractional),
        // 10 = FMULS (signed fractional), 11 = FMULSU (signed x unsigned fractional).
        const bool fractional = bit7 || bit3;
        const bool signed_a = bit7 || !bit3;
        const bool signed_b = bit7 && !bit3;
        aluMul(reg(d), reg(r), signed_a, signed_b, fractional);
        return 2;
    }

    // --- Two-register ALU and CPSE ------------------------------------------
    if ((op & 0xFC00u) == 0x0400u) { // CPC Rd, Rr (cumulative Z)
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        aluSub(reg(d), reg(r), flag(kFlagC), true);
        return 1;
    }
    if ((op & 0xFC00u) == 0x0800u) { // SBC Rd, Rr (cumulative Z)
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluSub(reg(d), reg(r), flag(kFlagC), true));
        return 1;
    }
    if ((op & 0xFC00u) == 0x0C00u) { // ADD Rd, Rr
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluAdd(reg(d), reg(r), false));
        return 1;
    }
    if ((op & 0xFC00u) == 0x1000u) { // CPSE Rd, Rr
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        if (reg(d) == reg(r))
            return skipNext();
        return 1;
    }
    if ((op & 0xFC00u) == 0x1400u) { // CP Rd, Rr
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        aluSub(reg(d), reg(r), false, false);
        return 1;
    }
    if ((op & 0xFC00u) == 0x1800u) { // SUB Rd, Rr
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluSub(reg(d), reg(r), false, false));
        return 1;
    }
    if ((op & 0xFC00u) == 0x1C00u) { // ADC Rd, Rr (non-cumulative Z)
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluAdd(reg(d), reg(r), flag(kFlagC)));
        return 1;
    }

    // --- AND / EOR / OR / MOV ----------------------------------------------
    if ((op & 0xFC00u) == 0x2000u) { // AND
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluLogic(static_cast<uint8_t>(reg(d) & reg(r))));
        return 1;
    }
    if ((op & 0xFC00u) == 0x2400u) { // EOR
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluLogic(static_cast<uint8_t>(reg(d) ^ reg(r))));
        return 1;
    }
    if ((op & 0xFC00u) == 0x2800u) { // OR
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, aluLogic(static_cast<uint8_t>(reg(d) | reg(r))));
        return 1;
    }
    if ((op & 0xFC00u) == 0x2C00u) { // MOV Rd, Rr
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        setReg(d, reg(r));
        return 1;
    }

    // --- Immediate ALU: CPI, SBCI, SUBI, ORI, ANDI ---------------------------
    if ((op & 0xF000u) == 0x3000u) { // CPI
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        aluSub(reg(d), k, false, false);
        return 1;
    }
    if ((op & 0xF000u) == 0x4000u) { // SBCI (cumulative Z)
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        setReg(d, aluSub(reg(d), k, flag(kFlagC), true));
        return 1;
    }
    if ((op & 0xF000u) == 0x5000u) { // SUBI
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        setReg(d, aluSub(reg(d), k, false, false));
        return 1;
    }
    if ((op & 0xF000u) == 0x6000u) { // ORI (SBR)
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        setReg(d, aluLogic(static_cast<uint8_t>(reg(d) | k)));
        return 1;
    }
    if ((op & 0xF000u) == 0x7000u) { // ANDI (CBR)
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        setReg(d, aluLogic(static_cast<uint8_t>(reg(d) & k)));
        return 1;
    }
    if ((op & 0xF000u) == 0xE000u) { // LDI
        const int d = 16 + ((op >> 4) & 0x0F);
        const uint8_t k = static_cast<uint8_t>(((op >> 4) & 0xF0u) | (op & 0x0Fu));
        setReg(d, k);
        return 1;
    }

    // --- LDD / STD (and LD/ST with Y/Z and no displacement) -------------------
    if ((op & 0xD208u) == 0x8000u) { // LDD Rd, Z+q
        const int d = (op >> 4) & 0x1F;
        const uint16_t addr = static_cast<uint16_t>(regPair(30) + displacement(op));
        setReg(d, dataRead8(addr));
        return 2;
    }
    if ((op & 0xD208u) == 0x8008u) { // LDD Rd, Y+q
        const int d = (op >> 4) & 0x1F;
        const uint16_t addr = static_cast<uint16_t>(regPair(28) + displacement(op));
        setReg(d, dataRead8(addr));
        return 2;
    }
    if ((op & 0xD208u) == 0x8200u) { // STD Z+q, Rr
        const int r = (op >> 4) & 0x1F;
        const uint16_t addr = static_cast<uint16_t>(regPair(30) + displacement(op));
        dataWrite8(addr, reg(r));
        return 2;
    }
    if ((op & 0xD208u) == 0x8208u) { // STD Y+q, Rr
        const int r = (op >> 4) & 0x1F;
        const uint16_t addr = static_cast<uint16_t>(regPair(28) + displacement(op));
        dataWrite8(addr, reg(r));
        return 2;
    }

    // --- 0x9000-0x9FFF block --------------------------------------------------
    if ((op & 0xFE0Fu) == 0x9000u) { // LDS Rd, k
        uint16_t addr = 0;
        if (!fetchWord(op_word_pc + 1u, addr))
            return 0;
        pc_ = op_word_pc + 2u;
        setReg((op >> 4) & 0x1F, dataRead8(addr));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9200u) { // STS k, Rr
        uint16_t addr = 0;
        if (!fetchWord(op_word_pc + 1u, addr))
            return 0;
        pc_ = op_word_pc + 2u;
        dataWrite8(addr, reg((op >> 4) & 0x1F));
        return 2;
    }

    // LD X / X+ / -X
    if ((op & 0xFE0Fu) == 0x900Cu) { // LD Rd, X
        setReg((op >> 4) & 0x1F, dataRead8(regPair(26)));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x900Du) { // LD Rd, X+
        const uint16_t x = regPair(26);
        const uint8_t value = dataRead8(x);
        setReg((op >> 4) & 0x1F, value);
        setRegPair(26, static_cast<uint16_t>(x + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x900Eu) { // LD Rd, -X
        const uint16_t x = static_cast<uint16_t>(regPair(26) - 1u);
        setRegPair(26, x);
        setReg((op >> 4) & 0x1F, dataRead8(x));
        return 2;
    }
    // LD Y+ / -Y (LD Y with q=0 is handled by the LDD block above)
    if ((op & 0xFE0Fu) == 0x9009u) { // LD Rd, Y+
        const uint16_t y = regPair(28);
        const uint8_t value = dataRead8(y);
        setReg((op >> 4) & 0x1F, value);
        setRegPair(28, static_cast<uint16_t>(y + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x900Au) { // LD Rd, -Y
        const uint16_t y = static_cast<uint16_t>(regPair(28) - 1u);
        setRegPair(28, y);
        setReg((op >> 4) & 0x1F, dataRead8(y));
        return 2;
    }
    // LD Z+ / -Z (LD Z with q=0 is handled by the LDD block above)
    if ((op & 0xFE0Fu) == 0x9001u) { // LD Rd, Z+
        const uint16_t z = regPair(30);
        const uint8_t value = dataRead8(z);
        setReg((op >> 4) & 0x1F, value);
        setRegPair(30, static_cast<uint16_t>(z + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9002u) { // LD Rd, -Z
        const uint16_t z = static_cast<uint16_t>(regPair(30) - 1u);
        setRegPair(30, z);
        setReg((op >> 4) & 0x1F, dataRead8(z));
        return 2;
    }

    // LPM / ELPM with explicit register
    if ((op & 0xFE0Fu) == 0x9004u || (op & 0xFE0Fu) == 0x9005u || (op & 0xFE0Fu) == 0x9006u
        || (op & 0xFE0Fu) == 0x9007u) {
        const bool extended = (op & 0x0002u) != 0;
        const bool post_inc = (op & 0x0001u) != 0;
        const int d = (op >> 4) & 0x1F;
        const uint16_t z = regPair(30);
        uint8_t value = 0;
        if (!readFlashByte(flashByteAddress(z, extended), value))
            return 0;
        if (post_inc) {
            const uint16_t next = static_cast<uint16_t>(z + 1u);
            setRegPair(30, next);
            if (extended && next == 0)
                rampz_ = static_cast<uint8_t>(rampz_ + 1u);
        }
        setReg(d, value);
        return 3;
    }

    // POP / PUSH
    if ((op & 0xFE0Fu) == 0x900Fu) { // POP
        setReg((op >> 4) & 0x1F, popByte());
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x920Fu) { // PUSH
        pushByte(reg((op >> 4) & 0x1F));
        return 2;
    }

    // ST X / X+ / -X
    if ((op & 0xFE0Fu) == 0x920Cu) { // ST X, Rr
        dataWrite8(regPair(26), reg((op >> 4) & 0x1F));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x920Du) { // ST X+, Rr
        const uint16_t x = regPair(26);
        dataWrite8(x, reg((op >> 4) & 0x1F));
        setRegPair(26, static_cast<uint16_t>(x + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x920Eu) { // ST -X, Rr
        const uint16_t x = static_cast<uint16_t>(regPair(26) - 1u);
        setRegPair(26, x);
        dataWrite8(x, reg((op >> 4) & 0x1F));
        return 2;
    }
    // ST Y+ / -Y (ST Y with q=0 is handled by the STD block above)
    if ((op & 0xFE0Fu) == 0x9209u) { // ST Y+, Rr
        const uint16_t y = regPair(28);
        dataWrite8(y, reg((op >> 4) & 0x1F));
        setRegPair(28, static_cast<uint16_t>(y + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x920Au) { // ST -Y, Rr
        const uint16_t y = static_cast<uint16_t>(regPair(28) - 1u);
        setRegPair(28, y);
        dataWrite8(y, reg((op >> 4) & 0x1F));
        return 2;
    }
    // ST Z+ / -Z (ST Z with q=0 is handled by the STD block above)
    if ((op & 0xFE0Fu) == 0x9201u) { // ST Z+, Rr
        const uint16_t z = regPair(30);
        dataWrite8(z, reg((op >> 4) & 0x1F));
        setRegPair(30, static_cast<uint16_t>(z + 1u));
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9202u) { // ST -Z, Rr
        const uint16_t z = static_cast<uint16_t>(regPair(30) - 1u);
        setRegPair(30, z);
        dataWrite8(z, reg((op >> 4) & 0x1F));
        return 2;
    }

    // XCH / LAS / LAC / LAT (Z pointer, no flags)
    if ((op & 0xFE0Fu) == 0x9204u) { // XCH
        const int r = (op >> 4) & 0x1F;
        const uint16_t z = regPair(30);
        const uint8_t mem = dataRead8(z);
        dataWrite8(z, reg(r));
        setReg(r, mem);
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9205u) { // LAS
        const int r = (op >> 4) & 0x1F;
        const uint16_t z = regPair(30);
        const uint8_t mem = dataRead8(z);
        dataWrite8(z, static_cast<uint8_t>(mem | reg(r)));
        setReg(r, mem);
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9206u) { // LAC
        const int r = (op >> 4) & 0x1F;
        const uint16_t z = regPair(30);
        const uint8_t mem = dataRead8(z);
        dataWrite8(z, static_cast<uint8_t>(mem & static_cast<uint8_t>(~reg(r))));
        setReg(r, mem);
        return 2;
    }
    if ((op & 0xFE0Fu) == 0x9207u) { // LAT
        const int r = (op >> 4) & 0x1F;
        const uint16_t z = regPair(30);
        const uint8_t mem = dataRead8(z);
        dataWrite8(z, static_cast<uint8_t>(mem ^ reg(r)));
        setReg(r, mem);
        return 2;
    }

    // --- Jumps, calls, returns ------------------------------------------------
    if (op == 0x9409u) { // IJMP
        const uint32_t target = regPair(30);
        if (!checkTarget(target, "Jump"))
            return 0;
        pc_ = target;
        return 2;
    }
    if (op == 0x9419u) { // EIJMP
        const uint32_t target = (static_cast<uint32_t>(eind_) << 16) | regPair(30);
        if (!checkTarget(target, "Jump"))
            return 0;
        pc_ = target;
        return 2;
    }
    if ((op & 0xFE0Eu) == 0x940Cu) { // JMP k
        uint16_t low = 0;
        if (!fetchWord(op_word_pc + 1u, low))
            return 0;
        const uint32_t target
            = static_cast<uint32_t>(low) | ((static_cast<uint32_t>(op) & 0x01u) << 16)
            | ((static_cast<uint32_t>(op) & 0x01F0u) << 13);
        if (!checkTarget(target, "Jump"))
            return 0;
        pc_ = target;
        return 3;
    }
    if ((op & 0xFE0Eu) == 0x940Eu) { // CALL k
        uint16_t low = 0;
        if (!fetchWord(op_word_pc + 1u, low))
            return 0;
        const uint32_t target
            = static_cast<uint32_t>(low) | ((static_cast<uint32_t>(op) & 0x01u) << 16)
            | ((static_cast<uint32_t>(op) & 0x01F0u) << 13);
        if (!checkTarget(target, "Call"))
            return 0;
        pc_ = op_word_pc + 2u;
        pushReturn(static_cast<uint16_t>(pc_));
        pc_ = target;
        return 4;
    }
    if (op == 0x9508u) { // RET
        const uint32_t target = popReturn();
        if (!checkTarget(target, "Return"))
            return 0;
        pc_ = target;
        return 4;
    }
    if (op == 0x9518u) { // RETI
        const uint32_t target = popReturn();
        if (!checkTarget(target, "Return"))
            return 0;
        setFlag(kFlagI, true);
        pc_ = target;
        return 4;
    }
    if (op == 0x9509u) { // ICALL
        const uint32_t target = regPair(30);
        if (!checkTarget(target, "Call"))
            return 0;
        pushReturn(static_cast<uint16_t>(op_word_pc + 1u));
        pc_ = target;
        return 3;
    }
    if (op == 0x9519u) { // EICALL
        const uint32_t target = (static_cast<uint32_t>(eind_) << 16) | regPair(30);
        if (!checkTarget(target, "Call"))
            return 0;
        pushReturn(static_cast<uint16_t>(op_word_pc + 1u));
        pc_ = target;
        return 4;
    }

    // --- One-register ALU / bit / shift operations ----------------------------
    if ((op & 0xFE0Fu) == 0x9400u) { // COM Rd
        const int d = (op >> 4) & 0x1F;
        const uint8_t value = reg(d);
        const uint8_t res = static_cast<uint8_t>(~value);
        sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagS | kFlagV | kFlagN | kFlagZ));
        setFlag(kFlagC, true);
        setFlag(kFlagN, (res & 0x80u) != 0);
        setFlag(kFlagZ, res == 0);
        setFlag(kFlagS, flag(kFlagN));
        setReg(d, res);
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9401u) { // NEG Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluSub(0, reg(d), false, false));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9402u) { // SWAP Rd
        const int d = (op >> 4) & 0x1F;
        const uint8_t value = reg(d);
        setReg(d, static_cast<uint8_t>((value << 4) | (value >> 4)));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9403u) { // INC Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluInc(reg(d)));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9405u) { // ASR Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluShiftRight(reg(d), true, false));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9406u) { // LSR Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluShiftRight(reg(d), false, false));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x9407u) { // ROR Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluShiftRight(reg(d), false, true));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x940Au) { // DEC Rd
        const int d = (op >> 4) & 0x1F;
        setReg(d, aluDec(reg(d)));
        return 1;
    }
    if ((op & 0xFE0Fu) == 0x940Bu) { // DES
        fail(QStringLiteral("Unsupported instruction DES (opcode 0x%1) at PC 0x%2")
                 .arg(static_cast<uint>(op), 4, 16, QLatin1Char('0'))
                 .arg(static_cast<qulonglong>(op_word_pc) * 2u, 4, 16, QLatin1Char('0')));
        return 0;
    }

    // BSET / BCLR
    if ((op & 0xFF8Fu) == 0x9408u) { // BSET s
        setSregBit((op >> 4) & 0x07, true);
        return 1;
    }
    if ((op & 0xFF8Fu) == 0x9488u) { // BCLR s
        setSregBit((op >> 4) & 0x07, false);
        return 1;
    }

    // SLEEP / BREAK / WDR / LPM R0 / ELPM R0 / SPM
    if (op == 0x9588u) { // SLEEP
        halted_ = true;
        return 1;
    }
    if (op == 0x9598u) { // BREAK
        halted_ = true;
        return 1;
    }
    if (op == 0x95A8u) { // WDR (watchdog not modelled)
        return 1;
    }
    if (op == 0x95C8u || op == 0x95D8u) { // LPM / ELPM (R0 implied, Z)
        const bool extended = (op == 0x95D8u);
        uint8_t value = 0;
        if (!readFlashByte(flashByteAddress(regPair(30), extended), value))
            return 0;
        setReg(0, value);
        return 3;
    }
    if (op == 0x95E8u || op == 0x95F8u) { // SPM / SPM Z+
        fail(QStringLiteral("Unsupported instruction SPM (opcode 0x%1) at PC 0x%2")
                 .arg(static_cast<uint>(op), 4, 16, QLatin1Char('0'))
                 .arg(static_cast<qulonglong>(op_word_pc) * 2u, 4, 16, QLatin1Char('0')));
        return 0;
    }

    // ADIW / SBIW
    if ((op & 0xFF00u) == 0x9600u || (op & 0xFF00u) == 0x9700u) {
        const bool subtract = (op & 0xFF00u) == 0x9700u;
        const int d = 24 + 2 * ((op >> 4) & 0x03);
        const uint16_t k = static_cast<uint16_t>((op & 0x0Fu) | ((op & 0x00C0u) >> 2));
        const uint16_t value = regPair(d);
        const bool old_msb = (value & 0x8000u) != 0;
        uint16_t res = 0;
        bool c = false;
        bool v = false;
        if (!subtract) {
            res = static_cast<uint16_t>(value + k);
            c = !(res & 0x8000u) && old_msb;
            v = !old_msb && (res & 0x8000u);
        } else {
            res = static_cast<uint16_t>(value - k);
            c = (res & 0x8000u) && !old_msb;
            v = old_msb && !(res & 0x8000u);
        }
        sreg_ = static_cast<uint8_t>(sreg_ & ~(kFlagS | kFlagV | kFlagN | kFlagZ | kFlagC));
        setFlag(kFlagC, c);
        setFlag(kFlagV, v);
        setFlag(kFlagN, (res & 0x8000u) != 0);
        setFlag(kFlagZ, res == 0);
        setFlag(kFlagS, flag(kFlagN) != flag(kFlagV));
        setRegPair(d, res);
        return 2;
    }

    // CBI / SBIC / SBI / SBIS (I/O addresses 0x00-0x1F -> data 0x20-0x3F)
    if ((op & 0xFF00u) == 0x9800u) { // CBI A, b
        const uint16_t addr = static_cast<uint16_t>(kIoBase + ((op >> 3) & 0x1F));
        const uint8_t bit = static_cast<uint8_t>(1u << (op & 0x07));
        dataWrite8(addr, static_cast<uint8_t>(dataRead8(addr) & static_cast<uint8_t>(~bit)));
        return 2;
    }
    if ((op & 0xFF00u) == 0x9900u) { // SBIC A, b
        const uint16_t addr = static_cast<uint16_t>(kIoBase + ((op >> 3) & 0x1F));
        if ((dataRead8(addr) & (1u << (op & 0x07))) == 0)
            return skipNext();
        return 1;
    }
    if ((op & 0xFF00u) == 0x9A00u) { // SBI A, b
        const uint16_t addr = static_cast<uint16_t>(kIoBase + ((op >> 3) & 0x1F));
        const uint8_t bit = static_cast<uint8_t>(1u << (op & 0x07));
        dataWrite8(addr, static_cast<uint8_t>(dataRead8(addr) | bit));
        return 2;
    }
    if ((op & 0xFF00u) == 0x9B00u) { // SBIS A, b
        const uint16_t addr = static_cast<uint16_t>(kIoBase + ((op >> 3) & 0x1F));
        if ((dataRead8(addr) & (1u << (op & 0x07))) != 0)
            return skipNext();
        return 1;
    }

    // MUL Rd, Rr
    if ((op & 0xFC00u) == 0x9C00u) {
        const int d = (op >> 4) & 0x1F;
        const int r = (op & 0x0F) | ((op & 0x0200u) >> 5);
        aluMul(reg(d), reg(r), false, false, false);
        return 2;
    }

    // --- IN / OUT -------------------------------------------------------------
    if ((op & 0xF800u) == 0xB000u) { // IN Rd, A
        const int d = (op >> 4) & 0x1F;
        const uint16_t a = static_cast<uint16_t>((op & 0x0Fu) | ((op & 0x0600u) >> 5));
        setReg(d, dataRead8(static_cast<uint16_t>(kIoBase + a)));
        return 1;
    }
    if ((op & 0xF800u) == 0xB800u) { // OUT A, Rr
        const int r = (op >> 4) & 0x1F;
        const uint16_t a = static_cast<uint16_t>((op & 0x0Fu) | ((op & 0x0600u) >> 5));
        dataWrite8(static_cast<uint16_t>(kIoBase + a), reg(r));
        return 1;
    }

    // --- RJMP / RCALL ---------------------------------------------------------
    if ((op & 0xF000u) == 0xC000u) { // RJMP k
        uint32_t target = 0;
        if (!relativeTarget(op_word_pc, relativeOffset(op, 12), target))
            return 0;
        pc_ = target;
        return 2;
    }
    if ((op & 0xF000u) == 0xD000u) { // RCALL k
        uint32_t target = 0;
        if (!relativeTarget(op_word_pc, relativeOffset(op, 12), target))
            return 0;
        pushReturn(static_cast<uint16_t>(op_word_pc + 1u));
        pc_ = target;
        return 3;
    }

    // --- Conditional branches --------------------------------------------------
    if ((op & 0xFC00u) == 0xF000u || (op & 0xFC00u) == 0xF400u) {
        const bool branch_if_set = (op & 0x0400u) == 0;
        const int s = op & 0x07;
        const bool bit = flag(static_cast<uint8_t>(1u << s));
        if (bit == branch_if_set) {
            const int32_t offset = signExtend(static_cast<uint32_t>((op >> 3) & 0x7Fu), 7);
            uint32_t target = 0;
            if (!relativeTarget(op_word_pc, offset, target))
                return 0;
            pc_ = target;
            return 2;
        }
        return 1;
    }

    // --- BLD / BST / SBRC / SBRS ----------------------------------------------
    if ((op & 0xFE08u) == 0xF800u) { // BLD Rd, b
        const int d = (op >> 4) & 0x1F;
        const int b = op & 0x07;
        const uint8_t mask = static_cast<uint8_t>(1u << b);
        uint8_t value = reg(d);
        if (flag(kFlagT))
            value = static_cast<uint8_t>(value | mask);
        else
            value = static_cast<uint8_t>(value & static_cast<uint8_t>(~mask));
        setReg(d, value);
        return 1;
    }
    if ((op & 0xFE08u) == 0xFA00u) { // BST Rd, b
        const int d = (op >> 4) & 0x1F;
        const int b = op & 0x07;
        setFlag(kFlagT, (reg(d) & (1u << b)) != 0);
        return 1;
    }
    if ((op & 0xFE08u) == 0xFC00u) { // SBRC Rd, b
        const int d = (op >> 4) & 0x1F;
        const int b = op & 0x07;
        if ((reg(d) & (1u << b)) == 0)
            return skipNext();
        return 1;
    }
    if ((op & 0xFE08u) == 0xFE00u) { // SBRS Rd, b
        const int d = (op >> 4) & 0x1F;
        const int b = op & 0x07;
        if ((reg(d) & (1u << b)) != 0)
            return skipNext();
        return 1;
    }

    // --- Illegal / unsupported -------------------------------------------------
    fail(QStringLiteral("Illegal or unsupported opcode 0x%1 at PC 0x%2")
             .arg(static_cast<uint>(op), 4, 16, QLatin1Char('0'))
             .arg(static_cast<qulonglong>(op_word_pc) * 2u, 4, 16, QLatin1Char('0')));
    return 0;
}

} // namespace swmcu::sim
