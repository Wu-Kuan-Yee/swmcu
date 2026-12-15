// SPDX-License-Identifier: MIT

#include "cpu_riscv.h"

#include <bit>
#include <exception>

namespace swmcu::sim {

namespace {

// misa: MXL = 1 (32-bit), extensions I and M.
constexpr uint32_t kMisa = 0x40001100u;

constexpr uint32_t kCsrMstatus = 0x300u;
constexpr uint32_t kCsrMisa = 0x301u;
constexpr uint32_t kCsrMtvec = 0x305u;
constexpr uint32_t kCsrMepc = 0x341u;
constexpr uint32_t kCsrMcause = 0x342u;
constexpr uint32_t kCsrMtval = 0x343u;
constexpr uint32_t kCsrMcycle = 0xB00u;
constexpr uint32_t kCsrMcycleh = 0xB80u;
constexpr uint32_t kCsrMhartid = 0xF14u;

QString hex32(uint32_t value)
{
    return QStringLiteral("0x%1").arg(value, 8, 16, QLatin1Char('0'));
}

int32_t signExtend(uint32_t value, int bits)
{
    const uint32_t shift = 32u - static_cast<uint32_t>(bits);
    return static_cast<int32_t>(value << shift) >> shift;
}

int32_t immI(uint32_t instr)
{
    return signExtend(instr >> 20, 12);
}

int32_t immS(uint32_t instr)
{
    const uint32_t value = ((instr >> 25) << 5) | ((instr >> 7) & 0x1Fu);
    return signExtend(value, 12);
}

int32_t immB(uint32_t instr)
{
    const uint32_t value = ((instr >> 31) << 12) | (((instr >> 7) & 0x1u) << 11)
        | (((instr >> 25) & 0x3Fu) << 5) | (((instr >> 8) & 0xFu) << 1);
    return signExtend(value, 13);
}

uint32_t immU(uint32_t instr)
{
    return instr & 0xFFFFF000u;
}

int32_t immJ(uint32_t instr)
{
    const uint32_t value = ((instr >> 31) << 20) | (((instr >> 12) & 0xFFu) << 12)
        | (((instr >> 20) & 0x1u) << 11) | (((instr >> 21) & 0x3FFu) << 1);
    return signExtend(value, 21);
}

uint32_t signExtend8(uint32_t value)
{
    return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(value)));
}

uint32_t signExtend16(uint32_t value)
{
    return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(value)));
}

int32_t asSigned(uint32_t value)
{
    return std::bit_cast<int32_t>(value);
}

// RV32M multiply/divide operations. All of them are pure functions of the
// operand registers; division by zero and signed overflow follow the ISA.
uint32_t multiplyDivide(uint32_t funct3, uint32_t a, uint32_t b)
{
    const int64_t sa = static_cast<int64_t>(asSigned(a));
    const int64_t sb = static_cast<int64_t>(asSigned(b));
    switch (funct3) {
    case 0u: // MUL: low 32 bits of the signed product
        return static_cast<uint32_t>(static_cast<uint64_t>(sa * sb));
    case 1u: // MULH: high 32 bits of the signed product
        return static_cast<uint32_t>(static_cast<uint64_t>(sa * sb) >> 32);
    case 2u: // MULHSU: high 32 bits of signed x unsigned
        return static_cast<uint32_t>(
            static_cast<uint64_t>(sa * static_cast<int64_t>(static_cast<uint64_t>(b))) >> 32);
    case 3u: // MULHU: high 32 bits of the unsigned product
        return static_cast<uint32_t>(
            (static_cast<uint64_t>(a) * static_cast<uint64_t>(b)) >> 32);
    case 4u: // DIV: quotient rounded toward zero
        if (b == 0u) {
            return 0xFFFFFFFFu;
        }
        if (a == 0x80000000u && b == 0xFFFFFFFFu) {
            return 0x80000000u; // signed overflow
        }
        return static_cast<uint32_t>(asSigned(a) / asSigned(b));
    case 5u: // DIVU
        return b == 0u ? 0xFFFFFFFFu : a / b;
    case 6u: // REM: remainder with the sign of the dividend
        if (b == 0u) {
            return a;
        }
        if (a == 0x80000000u && b == 0xFFFFFFFFu) {
            return 0u;
        }
        return static_cast<uint32_t>(asSigned(a) % asSigned(b));
    case 7u: // REMU
        return b == 0u ? a : a % b;
    default:
        return 0u;
    }
}

} // namespace

QString RiscvCpu::architecture() const
{
    return QStringLiteral("riscv");
}

QString RiscvCpu::coreName() const
{
    return QStringLiteral("RV32I (GD32VF103)");
}

void RiscvCpu::reset(Bus& bus)
{
    bus_ = &bus;
    regs_.fill(0u);
    pc_ = bus.bootAddress();
    cycles_ = 0;
    halted_ = false;
    faulted_ = false;
    faultMessage_.clear();
    mstatus_ = 0;
    mtvec_ = 0;
    mepc_ = 0;
    mcause_ = 0;
    mtval_ = 0;

    // A boot address that cannot hold instructions is reported right away so
    // the machine layer can stop before fetching zeros from unmapped memory.
    if (!bus.isExecutable(pc_)) {
        faulted_ = true;
        faultMessage_ = QStringLiteral("instruction fetch from unmapped address %1: reset vector is not executable")
                            .arg(hex32(pc_));
    }
}

uint64_t RiscvCpu::run(uint64_t maxCycles)
{
    if (bus_ == nullptr || halted_ || faulted_ || maxCycles == 0) {
        return 0;
    }

    const uint64_t startCycles = cycles_;
    try {
        while (!halted_ && !faulted_) {
            if (cycles_ - startCycles >= maxCycles) {
                break;
            }
            step();
        }
    } catch (const std::exception& error) {
        if (!faulted_) {
            faulted_ = true;
            halted_ = false;
            faultMessage_ = QStringLiteral("Bus error while executing at %1: %2")
                                .arg(hex32(pc_), QString::fromUtf8(error.what()));
        }
    } catch (...) {
        if (!faulted_) {
            faulted_ = true;
            halted_ = false;
            faultMessage_ = QStringLiteral("Unknown bus error while executing at %1").arg(hex32(pc_));
        }
    }
    return cycles_ - startCycles;
}

uint32_t RiscvCpu::pc() const
{
    return pc_;
}

uint64_t RiscvCpu::cycles() const
{
    return cycles_;
}

bool RiscvCpu::halted() const
{
    return halted_;
}

bool RiscvCpu::faulted() const
{
    return faulted_;
}

QString RiscvCpu::faultMessage() const
{
    return faultMessage_;
}

QVariantMap RiscvCpu::debugState() const
{
    QVariantMap state;
    for (int i = 0; i < 32; ++i) {
        state.insert(QStringLiteral("x%1").arg(i),
                     QVariant::fromValue<uint32_t>(regs_[static_cast<std::size_t>(i)]));
    }
    state.insert(QStringLiteral("pc"), QVariant::fromValue<uint32_t>(pc_));
    state.insert(QStringLiteral("cycles"), QVariant::fromValue<qulonglong>(static_cast<qulonglong>(cycles_)));
    return state;
}

void RiscvCpu::step()
{
    const uint32_t curPc = pc_;

    if ((curPc & 0x3u) != 0u) {
        faulted_ = true;
        faultMessage_ = QStringLiteral("Misaligned instruction fetch at %1: instructions must be 4-byte aligned (the C extension is not supported)")
                            .arg(hex32(curPc));
        return;
    }
    if (!bus_->isExecutable(curPc)) {
        faulted_ = true;
        faultMessage_ = QStringLiteral("instruction fetch from unmapped address %1").arg(hex32(curPc));
        return;
    }

    const uint32_t instr = bus_->read32(curPc, cycles_);

    if ((instr & 0x3u) != 0x3u) {
        faulted_ = true;
        faultMessage_ = QStringLiteral("Illegal instruction %1 at %2: 16-bit compressed instructions are not supported (RV32I only)")
                            .arg(hex32(instr), hex32(curPc));
        cycles_ += 1;
        return;
    }

    const uint32_t opcode = instr & 0x7Fu;
    const uint32_t rd = (instr >> 7) & 0x1Fu;
    const uint32_t funct3 = (instr >> 12) & 0x7u;
    const uint32_t rs1 = (instr >> 15) & 0x1Fu;
    const uint32_t rs2 = (instr >> 20) & 0x1Fu;
    const uint32_t funct7 = (instr >> 25) & 0x7Fu;

    uint32_t nextPc = curPc + 4u;
    uint64_t cost = 1;

    const auto illegal = [&](const char* reason) {
        QString message = QStringLiteral("Illegal instruction %1 at %2").arg(hex32(instr), hex32(curPc));
        if (reason != nullptr) {
            message += QStringLiteral(": ") + QString::fromLatin1(reason);
        }
        faulted_ = true;
        faultMessage_ = message;
        cycles_ += 1;
    };
    const auto illegalTarget = [&](uint32_t target) {
        faulted_ = true;
        faultMessage_ = QStringLiteral("Misaligned control-transfer target %1 from %2: instructions must be 4-byte aligned (the C extension is not supported)")
                            .arg(hex32(target), hex32(curPc));
        cycles_ += 1;
    };

    switch (opcode) {
    case 0x37u: // LUI
        writeReg(rd, immU(instr));
        break;

    case 0x17u: // AUIPC
        writeReg(rd, curPc + immU(instr));
        break;

    case 0x6Fu: { // JAL
        const uint32_t target = curPc + static_cast<uint32_t>(immJ(instr));
        if ((target & 0x3u) != 0u) {
            illegalTarget(target);
            return;
        }
        writeReg(rd, curPc + 4u);
        nextPc = target;
        cost = 2;
        break;
    }

    case 0x67u: { // JALR
        if (funct3 != 0u) {
            illegal("JALR requires funct3 = 0");
            return;
        }
        const uint32_t target = (regs_[rs1] + static_cast<uint32_t>(immI(instr))) & ~1u;
        if ((target & 0x3u) != 0u) {
            illegalTarget(target);
            return;
        }
        writeReg(rd, curPc + 4u);
        nextPc = target;
        cost = 2;
        break;
    }

    case 0x63u: { // BEQ / BNE / BLT / BGE / BLTU / BGEU
        const uint32_t a = regs_[rs1];
        const uint32_t b = regs_[rs2];
        bool taken = false;
        switch (funct3) {
        case 0u:
            taken = (a == b);
            break;
        case 1u:
            taken = (a != b);
            break;
        case 4u:
            taken = asSigned(a) < asSigned(b);
            break;
        case 5u:
            taken = asSigned(a) >= asSigned(b);
            break;
        case 6u:
            taken = a < b;
            break;
        case 7u:
            taken = a >= b;
            break;
        default:
            illegal("unknown branch funct3");
            return;
        }
        if (taken) {
            const uint32_t target = curPc + static_cast<uint32_t>(immB(instr));
            if ((target & 0x3u) != 0u) {
                illegalTarget(target);
                return;
            }
            nextPc = target;
            cost = 2;
        }
        break;
    }

    case 0x03u: { // LB / LH / LW / LBU / LHU
        const uint32_t addr = regs_[rs1] + static_cast<uint32_t>(immI(instr));
        switch (funct3) {
        case 0u: // LB
            writeReg(rd, signExtend8(bus_->read8(addr, cycles_)));
            break;
        case 1u: // LH
            writeReg(rd, signExtend16(readHalf(addr)));
            break;
        case 2u: // LW
            writeReg(rd, readWord(addr));
            break;
        case 4u: // LBU
            writeReg(rd, bus_->read8(addr, cycles_));
            break;
        case 5u: // LHU
            writeReg(rd, readHalf(addr));
            break;
        default:
            illegal("unknown load funct3");
            return;
        }
        cost = 2;
        break;
    }

    case 0x23u: { // SB / SH / SW
        const uint32_t addr = regs_[rs1] + static_cast<uint32_t>(immS(instr));
        switch (funct3) {
        case 0u: // SB
            bus_->write8(addr, static_cast<uint8_t>(regs_[rs2]), cycles_);
            break;
        case 1u: // SH
            writeHalf(addr, static_cast<uint16_t>(regs_[rs2]));
            break;
        case 2u: // SW
            writeWord(addr, regs_[rs2]);
            break;
        default:
            illegal("unknown store funct3");
            return;
        }
        cost = 2;
        break;
    }

    case 0x13u: { // ADDI / SLTI / SLTIU / XORI / ORI / ANDI / SLLI / SRLI / SRAI
        const uint32_t src = regs_[rs1];
        const int32_t imm = immI(instr);
        uint32_t result = 0;
        switch (funct3) {
        case 0u: // ADDI
            result = src + static_cast<uint32_t>(imm);
            break;
        case 2u: // SLTI
            result = asSigned(src) < imm ? 1u : 0u;
            break;
        case 3u: // SLTIU (the immediate is sign-extended before the unsigned compare)
            result = src < static_cast<uint32_t>(imm) ? 1u : 0u;
            break;
        case 4u: // XORI
            result = src ^ static_cast<uint32_t>(imm);
            break;
        case 6u: // ORI
            result = src | static_cast<uint32_t>(imm);
            break;
        case 7u: // ANDI
            result = src & static_cast<uint32_t>(imm);
            break;
        case 1u: // SLLI
            if (funct7 != 0x00u) {
                illegal("SLLI requires funct7 = 0");
                return;
            }
            result = src << (rs2 & 0x1Fu);
            break;
        case 5u: // SRLI / SRAI
            if (funct7 == 0x00u) {
                result = src >> (rs2 & 0x1Fu);
            } else if (funct7 == 0x20u) {
                result = static_cast<uint32_t>(asSigned(src) >> (rs2 & 0x1Fu));
            } else {
                illegal("invalid shift funct7");
                return;
            }
            break;
        }
        writeReg(rd, result);
        break;
    }

    case 0x33u: { // OP: ADD/SUB/SLL/SLT/SLTU/XOR/SRL/SRA/OR/AND, and RV32M
        const uint32_t a = regs_[rs1];
        const uint32_t b = regs_[rs2];
        uint32_t result = 0;
        if (funct7 == 0x00u) {
            switch (funct3) {
            case 0u:
                result = a + b;
                break;
            case 1u:
                result = a << (b & 0x1Fu);
                break;
            case 2u:
                result = asSigned(a) < asSigned(b) ? 1u : 0u;
                break;
            case 3u:
                result = a < b ? 1u : 0u;
                break;
            case 4u:
                result = a ^ b;
                break;
            case 5u:
                result = a >> (b & 0x1Fu);
                break;
            case 6u:
                result = a | b;
                break;
            case 7u:
                result = a & b;
                break;
            }
        } else if (funct7 == 0x20u) {
            switch (funct3) {
            case 0u: // SUB
                result = a - b;
                break;
            case 5u: // SRA
                result = static_cast<uint32_t>(asSigned(a) >> (b & 0x1Fu));
                break;
            default:
                illegal("invalid funct3 for funct7 = 0x20");
                return;
            }
        } else if (funct7 == 0x01u) {
            result = multiplyDivide(funct3, a, b);
        } else {
            illegal("unsupported OP funct7");
            return;
        }
        writeReg(rd, result);
        break;
    }

    case 0x0Fu: // FENCE / FENCE.I
        if (funct3 != 0u && funct3 != 1u) {
            illegal("unknown MISC-MEM funct3");
            return;
        }
        break;

    case 0x73u: { // SYSTEM: ECALL/EBREAK/WFI and Zicsr
        if (funct3 == 0u) {
            if (instr == 0x00000073u) { // ECALL
                faulted_ = true;
                faultMessage_ = QStringLiteral("ECALL at %1: environment calls are not supported by the simulator")
                                    .arg(hex32(curPc));
                cycles_ += 1;
                return;
            }
            if (instr == 0x00100073u) { // EBREAK
                faulted_ = true;
                faultMessage_ = QStringLiteral("EBREAK at %1: breakpoint trap").arg(hex32(curPc));
                cycles_ += 1;
                return;
            }
            if (instr == 0x10500073u) { // WFI: clean halt
                pc_ = nextPc;
                halted_ = true;
                cycles_ += 1;
                return;
            }
            illegal("unsupported SYSTEM instruction");
            return;
        }
        if (funct3 == 4u) {
            illegal("invalid CSR funct3");
            return;
        }

        const uint32_t csr = (instr >> 20) & 0xFFFu;
        const uint32_t oldValue = readCsr(csr);
        uint32_t source = 0;
        bool write = false;
        switch (funct3) {
        case 1u: // CSRRW
            source = regs_[rs1];
            write = true;
            break;
        case 2u: // CSRRS
            source = regs_[rs1];
            write = (rs1 != 0u);
            break;
        case 3u: // CSRRC
            source = regs_[rs1];
            write = (rs1 != 0u);
            break;
        case 5u: // CSRRWI
            source = rs1;
            write = true;
            break;
        case 6u: // CSRRSI
            source = rs1;
            write = (rs1 != 0u);
            break;
        case 7u: // CSRRCI
            source = rs1;
            write = (rs1 != 0u);
            break;
        default:
            illegal("invalid CSR funct3");
            return;
        }
        if (write) {
            switch (funct3) {
            case 1u:
            case 5u:
                writeCsr(csr, source);
                break;
            case 2u:
            case 6u:
                writeCsr(csr, oldValue | source);
                break;
            default: // CSRRC / CSRRCI
                writeCsr(csr, oldValue & ~source);
                break;
            }
        }
        writeReg(rd, oldValue);
        break;
    }

    default:
        illegal("unsupported opcode");
        return;
    }

    pc_ = nextPc;
    cycles_ += cost;
}

void RiscvCpu::writeReg(uint32_t index, uint32_t value)
{
    if (index != 0u) {
        regs_[index] = value;
    }
}

uint32_t RiscvCpu::readCsr(uint32_t address) const
{
    switch (address) {
    case kCsrMcycle:
        return static_cast<uint32_t>(cycles_);
    case kCsrMcycleh:
        return static_cast<uint32_t>(cycles_ >> 32);
    case kCsrMstatus:
        return mstatus_;
    case kCsrMisa:
        return kMisa;
    case kCsrMtvec:
        return mtvec_;
    case kCsrMepc:
        return mepc_;
    case kCsrMcause:
        return mcause_;
    case kCsrMtval:
        return mtval_;
    case kCsrMhartid:
        return 0u;
    default:
        return 0u;
    }
}

void RiscvCpu::writeCsr(uint32_t address, uint32_t value)
{
    switch (address) {
    case kCsrMstatus:
        mstatus_ = value;
        break;
    case kCsrMtvec:
        mtvec_ = value;
        break;
    case kCsrMepc:
        mepc_ = value;
        break;
    case kCsrMcause:
        mcause_ = value;
        break;
    case kCsrMtval:
        mtval_ = value;
        break;
    default:
        // mcycle, mcycleh, misa, mhartid and unknown CSRs ignore writes.
        break;
    }
}

uint16_t RiscvCpu::readHalf(uint32_t address)
{
    if ((address & 0x1u) == 0u) {
        return bus_->read16(address, cycles_);
    }
    const uint16_t low = bus_->read8(address, cycles_);
    const uint16_t high = bus_->read8(address + 1u, cycles_);
    return static_cast<uint16_t>(low | static_cast<uint16_t>(high << 8));
}

uint32_t RiscvCpu::readWord(uint32_t address)
{
    if ((address & 0x3u) == 0u) {
        return bus_->read32(address, cycles_);
    }
    if ((address & 0x1u) == 0u) {
        const uint32_t low = bus_->read16(address, cycles_);
        const uint32_t high = bus_->read16(address + 2u, cycles_);
        return low | (high << 16);
    }
    uint32_t value = 0;
    for (uint32_t i = 0; i < 4u; ++i) {
        value |= static_cast<uint32_t>(bus_->read8(address + i, cycles_)) << (8u * i);
    }
    return value;
}

void RiscvCpu::writeHalf(uint32_t address, uint16_t value)
{
    if ((address & 0x1u) == 0u) {
        bus_->write16(address, value, cycles_);
        return;
    }
    bus_->write8(address, static_cast<uint8_t>(value & 0xFFu), cycles_);
    bus_->write8(address + 1u, static_cast<uint8_t>(value >> 8), cycles_);
}

void RiscvCpu::writeWord(uint32_t address, uint32_t value)
{
    if ((address & 0x3u) == 0u) {
        bus_->write32(address, value, cycles_);
        return;
    }
    if ((address & 0x1u) == 0u) {
        bus_->write16(address, static_cast<uint16_t>(value & 0xFFFFu), cycles_);
        bus_->write16(address + 2u, static_cast<uint16_t>(value >> 16), cycles_);
        return;
    }
    for (uint32_t i = 0; i < 4u; ++i) {
        bus_->write8(address + i, static_cast<uint8_t>((value >> (8u * i)) & 0xFFu), cycles_);
    }
}

} // namespace swmcu::sim
