// SPDX-License-Identifier: MIT
//
// Standalone test harness for the ATmega328P (AVR) simulation core.
//
// Builds without the application: link this file with src/sim/cpu_avr.cpp and
// Qt6::Core.  From the repository root CMake project it is picked up
// automatically as the `test_avr_cpu` target (tests/test_*.cpp).
//
// Covered areas:
//   * reset state, debugState, architecture/coreName
//   * data-space mapping (registers, I/O, extended I/O, SRAM, internal SP/SREG)
//   * ALU and flag semantics (including cumulative Z for SBC/SBCI/CPC)
//   * branches, jumps, calls, returns, stack layout and pointer modes
//   * IN/OUT/SBI/CBI, LDS/STS, LPM/ELPM
//   * skip instructions (one- and two-word), cycle accounting and budgets
//   * fault handling (illegal opcodes, unsupported instructions, PC bounds,
//     non-executable memory, LPM bounds), halting and reset recovery
//   * a small hand-assembled program exercised end to end

#include "sim/bus.h"
#include "sim/cpu_avr.h"

#include <QString>
#include <QVariantMap>

#include <array>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

using namespace swmcu::sim;

namespace {

// ---------------------------------------------------------------------------
// Tiny test framework
// ---------------------------------------------------------------------------

int g_checks = 0;
int g_failures = 0;
const char* g_currentTest = "";

void reportFailure(const char* file, int line, const char* what, const std::string& detail)
{
    ++g_failures;
    std::fprintf(stderr, "FAIL [%s] %s:%d: %s%s%s\n", g_currentTest, file, line, what,
                 detail.empty() ? "" : " -- ", detail.c_str());
}

void expectTrue(bool condition, const char* expr, const char* file, int line)
{
    ++g_checks;
    if (!condition)
        reportFailure(file, line, expr, {});
}

void expectEqU(uint64_t actual, uint64_t expected, const char* expr, const char* file, int line)
{
    ++g_checks;
    if (actual != expected) {
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer), "got 0x%llx (%llu), expected 0x%llx (%llu)",
                      static_cast<unsigned long long>(actual), static_cast<unsigned long long>(actual),
                      static_cast<unsigned long long>(expected),
                      static_cast<unsigned long long>(expected));
        reportFailure(file, line, expr, buffer);
    }
}

void expectContains(const QString& actual, const char* needle, const char* file, int line)
{
    ++g_checks;
    if (!actual.contains(QString::fromLatin1(needle))) {
        reportFailure(file, line, "string contains", "got \"" + actual.toStdString() + "\", expected substring \""
                                                          + std::string(needle) + "\"");
    }
}

#define EXPECT_TRUE(cond) expectTrue((cond), #cond, __FILE__, __LINE__)
#define EXPECT_EQ(actual, expected) \
    expectEqU(static_cast<uint64_t>(actual), static_cast<uint64_t>(expected), #actual " == " #expected, __FILE__, __LINE__)
#define EXPECT_CONTAINS(text, needle) expectContains((text), (needle), __FILE__, __LINE__)

// ---------------------------------------------------------------------------
// Mock bus: 32 KiB flash, 64 KiB data space, optional executable window.
// ---------------------------------------------------------------------------

class MockBus final : public Bus {
public:
    static constexpr uint32_t kFlashSize = 32u * 1024u;
    static constexpr uint32_t kDataSize = 0x10000u;

    std::array<uint8_t, kFlashSize> flash{};
    std::array<uint8_t, kDataSize> data{};
    uint32_t exec_limit = kFlashSize;
    bool deny_reset_vector = false;

    uint64_t data_reads = 0;
    uint64_t data_writes = 0;
    uint32_t last_write_addr = 0;
    uint8_t last_write_value = 0;

    MockBus()
    {
        flash.fill(0xFF); // erased flash reads as an illegal opcode
        data.fill(0);
    }

    uint32_t bootAddress() const override { return 0; }

    uint8_t read8(uint32_t addr, uint64_t) override
    {
        ++data_reads;
        return addr < kDataSize ? data[addr] : 0;
    }
    uint16_t read16(uint32_t addr, uint64_t) override
    {
        return static_cast<uint16_t>(read8(addr, 0) | (static_cast<uint16_t>(read8(addr + 1, 0)) << 8));
    }
    uint32_t read32(uint32_t addr, uint64_t) override
    {
        return static_cast<uint32_t>(read16(addr, 0)) | (static_cast<uint32_t>(read16(addr + 2, 0)) << 16);
    }
    void write8(uint32_t addr, uint8_t value, uint64_t) override
    {
        ++data_writes;
        last_write_addr = addr;
        last_write_value = value;
        if (addr < kDataSize)
            data[addr] = value;
    }
    void write16(uint32_t addr, uint16_t value, uint64_t) override
    {
        write8(addr, static_cast<uint8_t>(value & 0xFF), 0);
        write8(addr + 1, static_cast<uint8_t>(value >> 8), 0);
    }
    void write32(uint32_t addr, uint32_t value, uint64_t) override
    {
        write16(addr, static_cast<uint16_t>(value & 0xFFFF), 0);
        write16(addr + 2, static_cast<uint16_t>(value >> 16), 0);
    }

    uint16_t readProgram16(uint32_t byteAddress) override
    {
        if (byteAddress + 1u >= kFlashSize)
            return 0xFFFF;
        return static_cast<uint16_t>(flash[byteAddress] | (static_cast<uint16_t>(flash[byteAddress + 1u]) << 8));
    }
    uint8_t readProgram8(uint32_t byteAddress) override
    {
        return byteAddress < kFlashSize ? flash[byteAddress] : 0;
    }

    bool isExecutable(uint32_t byteAddress) const override
    {
        if (deny_reset_vector && byteAddress == 0)
            return false;
        return byteAddress < exec_limit;
    }

    void loadProgram(const std::vector<uint16_t>& words)
    {
        for (size_t i = 0; i < words.size(); ++i) {
            const uint32_t addr = static_cast<uint32_t>(i) * 2u;
            flash[addr] = static_cast<uint8_t>(words[i] & 0xFFu);
            flash[addr + 1u] = static_cast<uint8_t>(words[i] >> 8);
        }
    }

    void putFlashByte(uint32_t addr, uint8_t value) { flash[addr] = value; }
};

// ---------------------------------------------------------------------------
// Instruction encoders (used to hand-assemble test programs).
// ---------------------------------------------------------------------------

constexpr uint16_t encRegReg(uint16_t base, int d, int r)
{
    return static_cast<uint16_t>(base | ((d & 0x1F) << 4) | (r & 0x0F) | ((r & 0x10) << 5));
}
constexpr uint16_t encImm(uint16_t base, int d, uint8_t k)
{
    return static_cast<uint16_t>(base | ((k & 0xF0u) << 4) | (((d - 16) & 0x0F) << 4) | (k & 0x0Fu));
}

constexpr uint16_t encNop() { return 0x0000; }
constexpr uint16_t encLdi(int d, uint8_t k) { return encImm(0xE000, d, k); }
constexpr uint16_t encAndi(int d, uint8_t k) { return encImm(0x7000, d, k); }
constexpr uint16_t encOri(int d, uint8_t k) { return encImm(0x6000, d, k); }
constexpr uint16_t encSubi(int d, uint8_t k) { return encImm(0x5000, d, k); }
constexpr uint16_t encSbci(int d, uint8_t k) { return encImm(0x4000, d, k); }
constexpr uint16_t encCpi(int d, uint8_t k) { return encImm(0x3000, d, k); }

constexpr uint16_t encAdd(int d, int r) { return encRegReg(0x0C00, d, r); }
constexpr uint16_t encAdc(int d, int r) { return encRegReg(0x1C00, d, r); }
constexpr uint16_t encSub(int d, int r) { return encRegReg(0x1800, d, r); }
constexpr uint16_t encSbc(int d, int r) { return encRegReg(0x0800, d, r); }
constexpr uint16_t encAnd(int d, int r) { return encRegReg(0x2000, d, r); }
constexpr uint16_t encOr(int d, int r) { return encRegReg(0x2800, d, r); }
constexpr uint16_t encEor(int d, int r) { return encRegReg(0x2400, d, r); }
constexpr uint16_t encCp(int d, int r) { return encRegReg(0x1400, d, r); }
constexpr uint16_t encCpc(int d, int r) { return encRegReg(0x0400, d, r); }
constexpr uint16_t encCpse(int d, int r) { return encRegReg(0x1000, d, r); }
constexpr uint16_t encMov(int d, int r) { return encRegReg(0x2C00, d, r); }
constexpr uint16_t encMul(int d, int r) { return encRegReg(0x9C00, d, r); }
constexpr uint16_t encMovw(int d, int r) { return static_cast<uint16_t>(0x0100 | ((d / 2) << 4) | (r / 2)); }
constexpr uint16_t encMuls(int d, int r) { return static_cast<uint16_t>(0x0200 | ((d - 16) << 4) | (r - 16)); }
constexpr uint16_t encMulsu(int d, int r) { return static_cast<uint16_t>(0x0300 | ((d - 16) << 4) | (r - 16)); }
constexpr uint16_t encFmul(int d, int r) { return static_cast<uint16_t>(0x0308 | ((d - 16) << 4) | (r - 16)); }
constexpr uint16_t encFmuls(int d, int r) { return static_cast<uint16_t>(0x0380 | ((d - 16) << 4) | (r - 16)); }
constexpr uint16_t encFmulsu(int d, int r) { return static_cast<uint16_t>(0x0388 | ((d - 16) << 4) | (r - 16)); }

constexpr uint16_t encCom(int d) { return static_cast<uint16_t>(0x9400 | (d << 4)); }
constexpr uint16_t encNeg(int d) { return static_cast<uint16_t>(0x9401 | (d << 4)); }
constexpr uint16_t encSwap(int d) { return static_cast<uint16_t>(0x9402 | (d << 4)); }
constexpr uint16_t encInc(int d) { return static_cast<uint16_t>(0x9403 | (d << 4)); }
constexpr uint16_t encAsr(int d) { return static_cast<uint16_t>(0x9405 | (d << 4)); }
constexpr uint16_t encLsr(int d) { return static_cast<uint16_t>(0x9406 | (d << 4)); }
constexpr uint16_t encRor(int d) { return static_cast<uint16_t>(0x9407 | (d << 4)); }
constexpr uint16_t encDec(int d) { return static_cast<uint16_t>(0x940A | (d << 4)); }
constexpr uint16_t encDes() { return 0x940B; }
constexpr uint16_t encAdiw(int d, uint16_t k)
{
    return static_cast<uint16_t>(0x9600 | (((k >> 4) & 0x03) << 6) | (((d - 24) / 2) << 4) | (k & 0x0F));
}
constexpr uint16_t encSbiw(int d, uint16_t k)
{
    return static_cast<uint16_t>(0x9700 | (((k >> 4) & 0x03) << 6) | (((d - 24) / 2) << 4) | (k & 0x0F));
}

constexpr uint16_t encBset(int s) { return static_cast<uint16_t>(0x9408 | ((s & 7) << 4)); }
constexpr uint16_t encBclr(int s) { return static_cast<uint16_t>(0x9488 | ((s & 7) << 4)); }
constexpr uint16_t encSec() { return encBset(0); }
constexpr uint16_t encClc() { return encBclr(0); }
constexpr uint16_t encSez() { return encBset(1); }
constexpr uint16_t encClz() { return encBclr(1); }
constexpr uint16_t encSei() { return encBset(7); }
constexpr uint16_t encCli() { return encBclr(7); }
constexpr uint16_t encBst(int d, int b) { return static_cast<uint16_t>(0xFA00 | ((d & 0x1F) << 4) | (b & 7)); }
constexpr uint16_t encBld(int d, int b) { return static_cast<uint16_t>(0xF800 | ((d & 0x1F) << 4) | (b & 7)); }
constexpr uint16_t encSbrc(int d, int b) { return static_cast<uint16_t>(0xFC00 | ((d & 0x1F) << 4) | (b & 7)); }
constexpr uint16_t encSbrs(int d, int b) { return static_cast<uint16_t>(0xFE00 | ((d & 0x1F) << 4) | (b & 7)); }

constexpr uint16_t encIn(int d, int a)
{
    return static_cast<uint16_t>(0xB000 | ((a & 0x30) << 5) | ((d & 0x1F) << 4) | (a & 0x0F));
}
constexpr uint16_t encOut(int a, int r)
{
    return static_cast<uint16_t>(0xB800 | ((a & 0x30) << 5) | ((r & 0x1F) << 4) | (a & 0x0F));
}
constexpr uint16_t encSbi(int a, int b) { return static_cast<uint16_t>(0x9A00 | ((a & 0x1F) << 3) | (b & 7)); }
constexpr uint16_t encCbi(int a, int b) { return static_cast<uint16_t>(0x9800 | ((a & 0x1F) << 3) | (b & 7)); }
constexpr uint16_t encSbic(int a, int b) { return static_cast<uint16_t>(0x9900 | ((a & 0x1F) << 3) | (b & 7)); }
constexpr uint16_t encSbis(int a, int b) { return static_cast<uint16_t>(0x9B00 | ((a & 0x1F) << 3) | (b & 7)); }

constexpr uint16_t encLds(int d) { return static_cast<uint16_t>(0x9000 | ((d & 0x1F) << 4)); }
constexpr uint16_t encSts(int r) { return static_cast<uint16_t>(0x9200 | ((r & 0x1F) << 4)); }
constexpr uint16_t encLdX(int d) { return static_cast<uint16_t>(0x900C | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdXp(int d) { return static_cast<uint16_t>(0x900D | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdmX(int d) { return static_cast<uint16_t>(0x900E | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdY(int d) { return static_cast<uint16_t>(0x8008 | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdYp(int d) { return static_cast<uint16_t>(0x9009 | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdmY(int d) { return static_cast<uint16_t>(0x900A | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdZ(int d) { return static_cast<uint16_t>(0x8000 | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdZp(int d) { return static_cast<uint16_t>(0x9001 | ((d & 0x1F) << 4)); }
constexpr uint16_t encLdmZ(int d) { return static_cast<uint16_t>(0x9002 | ((d & 0x1F) << 4)); }
constexpr uint16_t encStX(int r) { return static_cast<uint16_t>(0x920C | ((r & 0x1F) << 4)); }
constexpr uint16_t encStXp(int r) { return static_cast<uint16_t>(0x920D | ((r & 0x1F) << 4)); }
constexpr uint16_t encStmX(int r) { return static_cast<uint16_t>(0x920E | ((r & 0x1F) << 4)); }
constexpr uint16_t encStY(int r) { return static_cast<uint16_t>(0x8208 | ((r & 0x1F) << 4)); }
constexpr uint16_t encStYp(int r) { return static_cast<uint16_t>(0x9209 | ((r & 0x1F) << 4)); }
constexpr uint16_t encStmY(int r) { return static_cast<uint16_t>(0x920A | ((r & 0x1F) << 4)); }
constexpr uint16_t encStZ(int r) { return static_cast<uint16_t>(0x8200 | ((r & 0x1F) << 4)); }
constexpr uint16_t encStZp(int r) { return static_cast<uint16_t>(0x9201 | ((r & 0x1F) << 4)); }
constexpr uint16_t encStmZ(int r) { return static_cast<uint16_t>(0x9202 | ((r & 0x1F) << 4)); }

constexpr uint16_t encLdd(int d, uint16_t base, int q)
{
    return static_cast<uint16_t>(base | ((d & 0x1F) << 4) | ((q & 0x20) << 8) | ((q & 0x18) << 7) | (q & 0x07));
}
constexpr uint16_t encLddY(int d, int q) { return encLdd(d, 0x8008, q); }
constexpr uint16_t encLddZ(int d, int q) { return encLdd(d, 0x8000, q); }
constexpr uint16_t encStdY(int r, int q) { return encLdd(r, 0x8208, q); }
constexpr uint16_t encStdZ(int r, int q) { return encLdd(r, 0x8200, q); }

constexpr uint16_t encLpmR0() { return 0x95C8; }
constexpr uint16_t encLpm(int d) { return static_cast<uint16_t>(0x9004 | ((d & 0x1F) << 4)); }
constexpr uint16_t encLpmInc(int d) { return static_cast<uint16_t>(0x9005 | ((d & 0x1F) << 4)); }
constexpr uint16_t encElpm(int d) { return static_cast<uint16_t>(0x9006 | ((d & 0x1F) << 4)); }
constexpr uint16_t encElpmInc(int d) { return static_cast<uint16_t>(0x9007 | ((d & 0x1F) << 4)); }
constexpr uint16_t encElpmR0() { return 0x95D8; }

constexpr uint16_t encPush(int r) { return static_cast<uint16_t>(0x920F | ((r & 0x1F) << 4)); }
constexpr uint16_t encPop(int d) { return static_cast<uint16_t>(0x900F | ((d & 0x1F) << 4)); }

constexpr uint16_t encRjmp(int off) { return static_cast<uint16_t>(0xC000 | (off & 0x0FFF)); }
constexpr uint16_t encRcall(int off) { return static_cast<uint16_t>(0xD000 | (off & 0x0FFF)); }
constexpr uint16_t encBrbs(int s, int off) { return static_cast<uint16_t>(0xF000 | ((off & 0x7F) << 3) | (s & 7)); }
constexpr uint16_t encBrbc(int s, int off) { return static_cast<uint16_t>(0xF400 | ((off & 0x7F) << 3) | (s & 7)); }
constexpr uint16_t encIcall() { return 0x9509; }
constexpr uint16_t encIjmp() { return 0x9409; }
constexpr uint16_t encEicall() { return 0x9519; }
constexpr uint16_t encEijmp() { return 0x9419; }
constexpr uint16_t encRet() { return 0x9508; }
constexpr uint16_t encReti() { return 0x9518; }
constexpr uint16_t encSleep() { return 0x9588; }
constexpr uint16_t encBreak() { return 0x9598; }
constexpr uint16_t encWdr() { return 0x95A8; }
constexpr uint16_t encSpm() { return 0x95E8; }
constexpr uint16_t encSpmZ() { return 0x95F8; }

uint16_t encJmpWord0(uint32_t targetWord)
{
    return static_cast<uint16_t>(0x940C | ((targetWord >> 16) & 1u) | (((targetWord >> 17) & 0x0Fu) << 4));
}
uint16_t encCallWord0(uint32_t targetWord)
{
    return static_cast<uint16_t>(0x940E | ((targetWord >> 16) & 1u) | (((targetWord >> 17) & 0x0Fu) << 4));
}

// A small helper for writing hand-assembled programs with labels.
struct Program {
    std::vector<uint16_t> words;
    uint32_t here() const { return static_cast<uint32_t>(words.size()); }
    void add(uint16_t w) { words.push_back(w); }
    void lds(int d, uint16_t addr)
    {
        add(encLds(d));
        add(addr);
    }
    void sts(int r, uint16_t addr)
    {
        add(encSts(r));
        add(addr);
    }
    void jmpTo(uint32_t target)
    {
        add(encJmpWord0(target));
        add(static_cast<uint16_t>(target & 0xFFFFu));
    }
    void callTo(uint32_t target)
    {
        add(encCallWord0(target));
        add(static_cast<uint16_t>(target & 0xFFFFu));
    }
    void rjmpTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encRjmp(off));
    }
    void rcallTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encRcall(off));
    }
    void brneTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encBrbc(1, off));
    }
    void breqTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encBrbs(1, off));
    }
    void brloTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encBrbs(0, off));
    }
    void brshTo(uint32_t target)
    {
        const int32_t off = static_cast<int32_t>(target) - static_cast<int32_t>(here()) - 1;
        add(encBrbc(0, off));
    }
};

// ---------------------------------------------------------------------------
// CPU test rig
// ---------------------------------------------------------------------------

constexpr uint8_t F_C = 0x01;
constexpr uint8_t F_Z = 0x02;
constexpr uint8_t F_N = 0x04;
constexpr uint8_t F_V = 0x08;
constexpr uint8_t F_S = 0x10;
constexpr uint8_t F_H = 0x20;

struct Rig {
    MockBus bus;
    AvrCpu cpu;

    void load(const std::vector<uint16_t>& words)
    {
        bus.loadProgram(words);
        cpu.reset(bus);
    }
    void load(const Program& program) { load(program.words); }
    void reset() { cpu.reset(bus); }
    uint64_t step() { return cpu.run(1); }
    uint32_t pc() const { return cpu.pc(); }
    uint32_t reg(int index) const
    {
        return cpu.debugState().value(QStringLiteral("r%1").arg(index)).toUInt();
    }
    uint32_t sreg() const { return cpu.debugState().value(QStringLiteral("sreg")).toUInt(); }
    uint32_t sp() const { return cpu.debugState().value(QStringLiteral("sp")).toUInt(); }
    bool flag(int bit) const { return ((sreg() >> bit) & 1u) != 0; }
    QString faultMessage() const { return cpu.faultMessage(); }
};

void expectFlags(const Rig& rig, uint8_t expected, const char* what, const char* file, int line)
{
    ++g_checks;
    const uint8_t actual = static_cast<uint8_t>(rig.sreg() & 0x3Fu); // compare C,Z,N,V,S,H only
    const uint8_t want = static_cast<uint8_t>(expected & 0x3Fu);
    if (actual != want) {
        char buffer[200];
        std::snprintf(buffer, sizeof(buffer),
                      "%s: SREG[IHSTVN ZC] got 0x%02x (C=%d Z=%d N=%d V=%d S=%d H=%d) expected 0x%02x "
                      "(C=%d Z=%d N=%d V=%d S=%d H=%d)",
                      what, actual, (actual >> 0) & 1, (actual >> 1) & 1, (actual >> 2) & 1,
                      (actual >> 3) & 1, (actual >> 4) & 1, (actual >> 5) & 1, want, (want >> 0) & 1,
                      (want >> 1) & 1, (want >> 2) & 1, (want >> 3) & 1, (want >> 4) & 1,
                      (want >> 5) & 1);
        reportFailure(file, line, "flags", buffer);
    }
}
#define EXPECT_FLAGS(rig, expected) \
    expectFlags((rig), static_cast<uint8_t>(expected), #expected, __FILE__, __LINE__)

void runToPc(Rig& rig, uint32_t targetBytePc, int maxSteps = 20000)
{
    for (int i = 0; i < maxSteps; ++i) {
        if (rig.cpu.halted() || rig.cpu.faulted() || rig.pc() == targetBytePc)
            return;
        rig.cpu.run(1);
    }
    reportFailure(__FILE__, __LINE__, "runToPc", "target PC " + std::to_string(targetBytePc)
                                                   + " not reached; at " + std::to_string(rig.pc()));
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

void testResetAndDebugState()
{
    AvrCpu fresh;
    EXPECT_TRUE(fresh.architecture() == QStringLiteral("avr"));
    EXPECT_TRUE(fresh.coreName() == QStringLiteral("ATmega328P (AVR)"));
    EXPECT_EQ(fresh.pc(), 0u);
    EXPECT_EQ(fresh.cycles(), 0u);
    EXPECT_TRUE(!fresh.halted());
    EXPECT_TRUE(!fresh.faulted());
    EXPECT_TRUE(fresh.faultMessage().isEmpty());
    // Running a default-constructed core must fail cleanly, not crash.
    EXPECT_EQ(fresh.run(10), 0u);
    EXPECT_TRUE(fresh.faulted());
    EXPECT_CONTAINS(fresh.faultMessage(), "reset");

    Rig rig;
    rig.bus.loadProgram({encNop()});
    rig.cpu.reset(rig.bus);
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_TRUE(!rig.cpu.halted());
    EXPECT_EQ(rig.pc(), 0u);
    EXPECT_EQ(rig.cpu.cycles(), 0u);
    EXPECT_EQ(rig.sp(), 0x08FFu);
    EXPECT_EQ(rig.sreg(), 0u);
    for (int i = 0; i < 32; ++i)
        EXPECT_EQ(rig.reg(i), 0u);

    const QVariantMap state = rig.cpu.debugState();
    for (int i = 0; i < 32; ++i)
        EXPECT_TRUE(state.contains(QStringLiteral("r%1").arg(i)));
    EXPECT_TRUE(state.contains(QStringLiteral("sp")));
    EXPECT_TRUE(state.contains(QStringLiteral("sreg")));
    EXPECT_TRUE(state.contains(QStringLiteral("pc")));
    EXPECT_TRUE(state.contains(QStringLiteral("cycles")));
    EXPECT_TRUE(state.contains(QStringLiteral("halted")));
    EXPECT_EQ(state.value(QStringLiteral("sp")).toUInt(), 0x08FFu);
    EXPECT_EQ(state.value(QStringLiteral("pc")).toUInt(), 0u);
    EXPECT_EQ(state.value(QStringLiteral("cycles")).toULongLong(), 0ull);

    // Reset vector rejected by the bus.
    MockBus denied;
    denied.deny_reset_vector = true;
    denied.loadProgram({encNop()});
    AvrCpu cpu;
    cpu.reset(denied);
    EXPECT_TRUE(cpu.faulted());
    EXPECT_CONTAINS(cpu.faultMessage(), "Reset vector");
    EXPECT_EQ(cpu.run(10), 0u);

    // Reset clears a previous fault.
    rig.bus.flash.fill(0xFF);
    rig.bus.loadProgram({0xFFFFu});
    rig.reset();
    EXPECT_EQ(rig.cpu.run(10), 0u);
    EXPECT_TRUE(rig.cpu.faulted());
    rig.bus.loadProgram({encNop()});
    rig.reset();
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_TRUE(rig.faultMessage().isEmpty());
    EXPECT_EQ(rig.cpu.cycles(), 0u);
    EXPECT_EQ(rig.pc(), 0u);
}

void testDataSpaceMapping()
{
    // I/O 0x05 maps to data 0x25; extended I/O/SRAM pass through to the bus.
    Program p;
    p.add(encLdi(16, 0xAB));
    p.add(encOut(0x05, 16));          // PORTB (I/O 0x05 -> data 0x25)
    p.add(encIn(17, 0x05));           // r17 = 0xAB
    p.add(encSbi(0x05, 2));           // set bit 2 -> 0xAF
    p.add(encCbi(0x05, 0));           // clear bit 0 -> 0xAE
    p.add(encOut(0x00, 16));          // I/O 0x00 -> data 0x20
    p.add(encOut(0x3F, 16));          // SREG via OUT
    p.add(encIn(18, 0x3F));           // r18 = SREG (0xAB)
    p.add(encLdi(16, 0x77));
    p.add(encMov(5, 16));             // r5 = 0x77, must not touch bus
    p.sts(16, 0x0100);
    p.lds(19, 0x0100);
    p.sts(16, 0x08FF);                 // RAMEND
    p.lds(20, 0x08FF);
    p.sts(16, 0x1234);                 // beyond RAM: forwarded, no fault
    p.lds(21, 0x1234);
    p.sts(16, 0xFFFF);                 // highest data address: forwarded
    p.lds(22, 0xFFFF);
    p.sts(16, 0x00FF);                 // extended I/O
    p.lds(23, 0x00FF);
    p.add(encLdi(26, 0x1A));
    p.add(encLdi(27, 0x00));          // X = 0x001A (points into the register file)
    p.add(encLdi(16, 0x5A));
    p.add(encStX(16));                // X=0x001A -> r26 (data 0x1A)
    // RAMPZ (I/O 0x3B -> data 0x5B) and EIND (I/O 0x3C -> data 0x5C) are internal.
    p.add(encLdi(16, 0x5A));
    p.add(encOut(0x3B, 16));
    p.add(encIn(24, 0x3B));
    p.add(encLdi(16, 0xA5));
    p.add(encOut(0x3C, 16));
    p.add(encIn(25, 0x3C));
    const uint32_t spin = p.here();
    p.add(encRjmp(-1));

    Rig rig;
    rig.load(p);
    rig.bus.data[0x0100] = 0x00;

    runToPc(rig, spin * 2u, 200);
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_EQ(rig.bus.data[0x25], 0xAEu);
    EXPECT_EQ(rig.bus.data[0x20], 0xABu);
    EXPECT_EQ(rig.bus.data[0x100], 0x77u);
    EXPECT_EQ(rig.bus.data[0x8FF], 0x77u);
    EXPECT_EQ(rig.bus.data[0x1234], 0x77u);
    EXPECT_EQ(rig.bus.data[0xFFFF], 0x77u);
    EXPECT_EQ(rig.bus.data[0x00FF], 0x77u);
    EXPECT_EQ(rig.reg(17), 0xABu);
    EXPECT_EQ(rig.reg(18), 0xABu);
    EXPECT_EQ(rig.reg(19), 0x77u);
    EXPECT_EQ(rig.reg(20), 0x77u);
    EXPECT_EQ(rig.reg(21), 0x77u);
    EXPECT_EQ(rig.reg(22), 0x77u);
    EXPECT_EQ(rig.reg(23), 0x77u);
    EXPECT_EQ(rig.reg(24), 0x5Au); // RAMPZ read back
    EXPECT_EQ(rig.reg(25), 0xA5u); // EIND read back
    EXPECT_EQ(rig.reg(26), 0x5Au); // ST X, r16 wrote data 0x1A (r26)
    EXPECT_EQ(rig.bus.data[0x05], 0u); // registers are never forwarded to the bus
    EXPECT_EQ(rig.bus.data[0x1A], 0u);
    EXPECT_EQ(rig.bus.data[0x5B], 0u); // internal RAMPZ/EIND not forwarded
    EXPECT_EQ(rig.bus.data[0x5C], 0u);
    // r5 was set; no data-space write went to 0x0005.
    EXPECT_EQ(rig.bus.data[0x05], 0u);
}

void testInOutSbiCbiAndSreg()
{
    Program p;
    p.add(encLdi(16, 0x00));
    p.add(encOut(0x05, 16));
    p.add(encSbi(0x05, 0));
    p.add(encSbi(0x05, 3));
    p.add(encIn(17, 0x05));
    p.add(encCbi(0x05, 3));
    p.add(encIn(18, 0x05));
    p.add(encLdi(16, 0x80));
    p.add(encOut(0x3F, 16)); // SREG = I
    p.add(encIn(19, 0x3F));
    p.add(encCli());
    p.add(encSei());
    p.add(encIn(20, 0x3F));
    p.add(encSez());
    p.add(encIn(21, 0x3F));
    p.add(encClz());
    p.add(encIn(22, 0x3F));
    const uint32_t spin = p.here();
    p.add(encRjmp(-1));

    Rig rig;
    rig.load(p);
    runToPc(rig, spin * 2u, 100);
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_EQ(rig.bus.data[0x25], 0x01u);
    EXPECT_EQ(rig.reg(17), 0x09u);
    EXPECT_EQ(rig.reg(18), 0x01u);
    EXPECT_EQ(rig.reg(19), 0x80u);
    EXPECT_EQ(rig.reg(20), 0x80u);
    EXPECT_EQ(rig.reg(21), 0x82u);
    EXPECT_EQ(rig.reg(22), 0x80u);

    // SPL/SPH are internal: OUT updates SP, IN reads it, bus is not touched.
    Program q;
    q.add(encLdi(16, 0x34));
    q.add(encOut(0x3D, 16)); // SPL = 0x34
    q.add(encLdi(17, 0x02));
    q.add(encOut(0x3E, 17)); // SPH = 0x02 -> SP = 0x0234
    q.add(encIn(18, 0x3D));
    q.add(encIn(19, 0x3E));
    const uint32_t spin2 = q.here();
    q.add(encRjmp(-1));
    Rig rig2;
    rig2.load(q);
    runToPc(rig2, spin2 * 2u, 100);
    EXPECT_EQ(rig2.sp(), 0x0234u);
    EXPECT_EQ(rig2.reg(18), 0x34u);
    EXPECT_EQ(rig2.reg(19), 0x02u);
    EXPECT_EQ(rig2.bus.data[0x5D], 0u);
    EXPECT_EQ(rig2.bus.data[0x5E], 0u);
}

void testAluFlags()
{
    // Helper: load two registers with LDI, execute a register instruction, and
    // inspect the flags left by the last instruction (LDI does not touch SREG).
    auto runRegOp = [](uint16_t op, uint8_t a, uint8_t b, Rig& rig, int dest = 16, int src = 17) {
        Program p;
        p.add(encLdi(dest, a));
        p.add(encLdi(src, b));
        p.add(op);
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
    };

    {
        Rig rig;
        runRegOp(encAdd(16, 17), 0x7F, 0x01, rig);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_H | F_V | F_N); // H,V,N
        EXPECT_EQ(rig.cpu.cycles(), 3u);
    }
    {
        Rig rig;
        runRegOp(encAdd(16, 17), 0xFF, 0x01, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_H | F_Z | F_C);
    }
    {
        Rig rig;
        runRegOp(encAdd(16, 17), 0x80, 0x80, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_V | F_Z | F_S | F_C); // V=1,Z=1,N=0,S=1,C=1
    }
    {
        // ADC with carry-in: 0x7F + 0x00 + 1 = 0x80 (H=1, V=1, N=1, C=0)
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x7F));
        p.add(encLdi(17, 0x00));
        p.add(encSec());
        p.add(encAdc(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 4u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_H | F_V | F_N);
        EXPECT_EQ(rig.cpu.cycles(), 4u);
    }
    {
        // ADC Z is NOT cumulative: old Z=0, result=0 -> Z=1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x01));
        p.add(encLdi(17, 0x01));
        p.add(encSub(16, 17)); // result 0 -> Z=1 actually
        p.add(encLdi(16, 0x01)); // LDI leaves Z=1
        p.add(encLdi(17, 0x02));
        p.add(encSub(16, 17)); // 0x01-0x02=0xFF -> Z=0
        p.add(encLdi(16, 0x00));
        p.add(encLdi(17, 0x00));
        p.add(encAdc(16, 17)); // 0+0+C(1 from 1-2 borrow) = 1 -> Z=0
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 9u * 2u, 20);
        EXPECT_EQ(rig.reg(16), 0x01u);
        EXPECT_EQ(rig.flag(1), false);
    }
    {
        // ADC does set Z when the result is zero even though an earlier Z was 0.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x01));
        p.add(encLdi(17, 0x02));
        p.add(encSub(16, 17)); // Z=0, C=1
        p.add(encLdi(16, 0x00));
        p.add(encLdi(17, 0x00));
        p.add(encClc()); // C=0
        p.add(encAdc(16, 17)); // 0+0+0 = 0 -> Z=1
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 7u * 2u, 20);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_TRUE(rig.flag(1));
    }
    {
        // SUB 0x00 - 0x01: C,H,N,S set.
        Rig rig;
        runRegOp(encSub(16, 17), 0x00, 0x01, rig);
        EXPECT_EQ(rig.reg(16), 0xFFu);
        EXPECT_FLAGS(rig, F_C | F_H | F_N | F_S);
    }
    {
        // SUB 0x80 - 0x01 = 0x7F: H=1 (low nibble borrow), V=1, S=1.
        Rig rig;
        runRegOp(encSub(16, 17), 0x80, 0x01, rig);
        EXPECT_EQ(rig.reg(16), 0x7Fu);
        EXPECT_FLAGS(rig, F_H | F_V | F_S);
    }
    {
        // 16-bit subtract: 0x0100 - 0x0001 = 0x00FF via SUB/SBC.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x00));
        p.add(encLdi(25, 0x01));
        p.add(encLdi(18, 0x01));
        p.add(encLdi(19, 0x00));
        p.add(encSub(24, 18)); // 0x00 - 0x01 = 0xFF, C=1
        p.add(encSbc(25, 19)); // 0x01 - 0x00 - 1 = 0x00, Z remains 0 (cumulative)
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 6u * 2u, 20);
        EXPECT_EQ(rig.reg(24), 0xFFu);
        EXPECT_EQ(rig.reg(25), 0x00u);
        EXPECT_TRUE(!rig.flag(1)); // cumulative Z with old Z=0
        EXPECT_TRUE(!rig.flag(0)); // no final borrow: 0x0100 - 0x0001 = 0x00FF
    }
    {
        // 16-bit equality with CP/CPC: equal -> Z stays set.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x34));
        p.add(encLdi(25, 0x12));
        p.add(encLdi(18, 0x34));
        p.add(encLdi(19, 0x12));
        p.add(encCp(24, 18));  // equal -> Z=1, C=0
        p.add(encCpc(25, 19)); // equal + no borrow -> Z=1
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 6u * 2u, 20);
        EXPECT_TRUE(rig.flag(1));
        EXPECT_TRUE(!rig.flag(0));
        EXPECT_EQ(rig.reg(24), 0x34u); // CP/CPC do not modify operands
        EXPECT_EQ(rig.reg(25), 0x12u);
    }
    {
        // 16-bit equality with unequal low byte and equal high byte: cumulative
        // Z must stay clear after CPC (0x1234 != 0x1235).
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x34));
        p.add(encLdi(25, 0x12));
        p.add(encLdi(18, 0x35));
        p.add(encLdi(19, 0x12));
        p.add(encCp(24, 18));  // 0x34-0x35 = 0xFF: Z=0, C=1
        p.add(encCpc(25, 19)); // 0x12-0x12-1 = 0xFF: Z=0
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 6u * 2u, 20);
        EXPECT_TRUE(!rig.flag(1));
    }
    {
        // 16-bit compare with high-byte difference only: 0x1200 vs 0x1300.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x00));
        p.add(encLdi(25, 0x12));
        p.add(encLdi(18, 0x00));
        p.add(encLdi(19, 0x13));
        p.add(encCp(24, 18));  // equal low -> Z=1, C=0
        p.add(encCpc(25, 19)); // 0x12-0x13 = 0xFF -> Z=0, C=1
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 6u * 2u, 20);
        EXPECT_TRUE(!rig.flag(1));
        EXPECT_TRUE(rig.flag(0));
        EXPECT_TRUE(rig.flag(2)); // N=1
    }
    {
        // SBCI cumulative Z: 0x0101 - 0x0000 should not report zero.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x01));
        p.add(encLdi(25, 0x01));
        p.add(encSubi(24, 0x00)); // 0x01 -> Z=0
        p.add(encSbci(25, 0x00)); // result 0x01 (nonzero)
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 4u * 2u, 20);
        EXPECT_EQ(rig.reg(25), 0x01u);
        EXPECT_TRUE(!rig.flag(1));
        EXPECT_TRUE(!rig.flag(0));

        // SBCI with old Z=0 and result 0 must clear Z.
        Rig rig2;
        Program q;
        q.add(encLdi(24, 0x01));
        q.add(encLdi(25, 0x00));
        q.add(encSubi(24, 0x00)); // Z=0 (0x01)
        q.add(encSbci(25, 0x00)); // 0x00 - 0 - 0 = 0, but old Z=0 -> Z=0
        q.add(encRjmp(-1));
        rig2.load(q);
        runToPc(rig2, 4u * 2u, 20);
        EXPECT_EQ(rig2.reg(25), 0x00u);
        EXPECT_TRUE(!rig2.flag(1));

        // Cumulative Z: old Z=1 and result 0 keeps Z=1.
        Rig rig3;
        Program r;
        r.add(encLdi(24, 0x00));
        r.add(encLdi(25, 0x00));
        r.add(encSubi(24, 0x00)); // Z=1
        r.add(encSbci(25, 0x00)); // 0 - 0 - 0 = 0, old Z=1 -> Z=1
        r.add(encRjmp(-1));
        rig3.load(r);
        runToPc(rig3, 4u * 2u, 20);
        EXPECT_TRUE(rig3.flag(1));
    }
    {
        // CP / CPI set flags like SUB but leave registers intact.
        Rig rig;
        runRegOp(encCp(16, 17), 0x10, 0x20, rig);
        EXPECT_EQ(rig.reg(16), 0x10u);
        EXPECT_FLAGS(rig, F_C | F_N | F_S);
    }
    {
        Rig rig;
        runRegOp(encCpi(16, 0x20), 0x10, 0x00, rig); // second LDI overwrites r17 only
        EXPECT_EQ(rig.reg(16), 0x10u);
        EXPECT_FLAGS(rig, F_C | F_N | F_S);
    }
    {
        // AND/OR/EOR: V cleared, C and H preserved.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xF0));
        p.add(encLdi(17, 0x0F));
        p.add(encSec());
        p.add(encBset(5)); // SEH
        p.add(encAnd(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 5u * 2u, 20);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_H | F_Z | F_C); // H,C preserved; Z set; V,N,S clear
    }
    {
        Rig rig;
        runRegOp(encOr(16, 17), 0x80, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_N | F_S);
    }
    {
        Rig rig;
        runRegOp(encEor(16, 17), 0xFF, 0xFF, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        Rig rig;
        runRegOp(encAndi(16, 0x0F), 0xF5, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x05u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        Rig rig;
        runRegOp(encOri(16, 0x80), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x81u);
        EXPECT_FLAGS(rig, F_N | F_S);
    }
    {
        // COM: C=1, V=0, H preserved.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x00));
        p.add(encBset(5)); // H=1
        p.add(encCom(16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0xFFu);
        EXPECT_FLAGS(rig, F_H | F_N | F_S | F_C);
    }
    {
        Rig rig;
        runRegOp(encCom(16), 0xFF, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z | F_C);
    }
    {
        // NEG: 0x80 -> 0x80 (V=1, C=1, N=1, S=0)
        Rig rig;
        runRegOp(encNeg(16), 0x80, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_V | F_N | F_C);
    }
    {
        Rig rig;
        runRegOp(encNeg(16), 0x00, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        Rig rig;
        runRegOp(encNeg(16), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0xFFu);
        EXPECT_FLAGS(rig, F_H | F_N | F_S | F_C);
    }
    {
        // INC: V set only for 0x7F -> 0x80; C and H preserved.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x7F));
        p.add(encSec());
        p.add(encBset(5)); // H=1
        p.add(encInc(16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 4u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_H | F_V | F_N | F_C);
    }
    {
        Rig rig;
        runRegOp(encInc(16), 0xFF, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        // DEC: V set only for 0x80 -> 0x7F; C and H preserved.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encSec());
        p.add(encBset(5));
        p.add(encDec(16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 4u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0x7Fu);
        EXPECT_FLAGS(rig, F_H | F_V | F_S | F_C);
    }
    {
        Rig rig;
        runRegOp(encDec(16), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        // LSL = ADD Rd,Rd: 0x81 -> 0x02, C=1, V=1, S=1.
        Rig rig;
        runRegOp(encAdd(16, 16), 0x81, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x02u);
        EXPECT_FLAGS(rig, F_V | F_S | F_C);
    }
    {
        // ROL = ADC Rd,Rd: C=1, 0x80 -> 0x01, C=1, V=1, S=1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encSec());
        p.add(encAdc(16, 16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0x01u);
        EXPECT_FLAGS(rig, F_V | F_S | F_C);
    }
    {
        // LSR: 0x01 -> 0x00, C=1, V=1, S=1, Z=1.
        Rig rig;
        runRegOp(encLsr(16), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z | F_V | F_S | F_C);
    }
    {
        Rig rig;
        runRegOp(encLsr(16), 0x80, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x40u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        // ASR: 0x81 -> 0xC0, C=1, N=1, V=0, S=1.
        Rig rig;
        runRegOp(encAsr(16), 0x81, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0xC0u);
        EXPECT_FLAGS(rig, F_N | F_S | F_C);
    }
    {
        Rig rig;
        runRegOp(encAsr(16), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z | F_V | F_S | F_C);
    }
    {
        // ROR with carry-in 1: 0x01 -> 0x80, C=1, N=1, V=0, S=1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x01));
        p.add(encSec());
        p.add(encRor(16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0x80u);
        EXPECT_FLAGS(rig, F_N | F_S | F_C);
    }
    {
        // ROR with carry-in 0: 0x01 -> 0x00, C=1, V=1, S=1, Z=1.
        Rig rig;
        runRegOp(encRor(16), 0x01, 0x00, rig);
        EXPECT_EQ(rig.reg(16), 0x00u);
        EXPECT_FLAGS(rig, F_Z | F_V | F_S | F_C);
    }
    {
        // SWAP: no flags affected.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x3A));
        p.add(encSec());
        p.add(encSwap(16));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(16), 0xA3u);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // ADIW / SBIW.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0xFF));
        p.add(encLdi(25, 0xFF));
        p.add(encAdiw(24, 1)); // 0xFFFF + 1 = 0x0000, C=1, Z=1
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(24), 0x00u);
        EXPECT_EQ(rig.reg(25), 0x00u);
        EXPECT_FLAGS(rig, F_Z | F_C);
        EXPECT_EQ(rig.cpu.cycles(), 4u); // LDI + LDI + ADIW(2)
    }
    {
        Rig rig;
        Program p;
        p.add(encLdi(24, 0xFF));
        p.add(encLdi(25, 0x7F));
        p.add(encAdiw(24, 1)); // 0x7FFF + 1 = 0x8000, V=1, N=1, C=0
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(24), 0x00u);
        EXPECT_EQ(rig.reg(25), 0x80u);
        EXPECT_FLAGS(rig, F_V | F_N);
    }
    {
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x00));
        p.add(encLdi(25, 0x00));
        p.add(encSbiw(24, 1)); // 0x0000 - 1 = 0xFFFF, C=1, N=1, S=1
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(24), 0xFFu);
        EXPECT_EQ(rig.reg(25), 0xFFu);
        EXPECT_FLAGS(rig, F_N | F_S | F_C);
    }
    {
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x00));
        p.add(encLdi(25, 0x80));
        p.add(encSbiw(24, 1)); // 0x8000 - 1 = 0x7FFF, V=1, S=1, C=0
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(24), 0xFFu);
        EXPECT_EQ(rig.reg(25), 0x7Fu);
        EXPECT_FLAGS(rig, F_V | F_S);
    }
    {
        // H flag is not affected by ADIW/SBIW.
        Rig rig;
        Program p;
        p.add(encLdi(24, 0x01));
        p.add(encLdi(25, 0x00));
        p.add(encBset(5)); // H=1
        p.add(encAdiw(24, 1));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 4u * 2u, 10);
        EXPECT_FLAGS(rig, F_H);
    }
}

void testMultiplyAndMov()
{
    {
        // MUL 0xFF * 0xFF = 0xFE01: C = bit 15, Z = 0; other flags preserved.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xFF));
        p.add(encOut(0x3F, 16)); // SREG = 0xFF (all flags set)
        p.add(encLdi(16, 0xFF));
        p.add(encLdi(17, 0xFF));
        p.add(encMul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 5u * 2u, 20);
        EXPECT_EQ(rig.reg(0), 0x01u);
        EXPECT_EQ(rig.reg(1), 0xFEu);
        // I,T,H,S,V,N preserved; Z cleared; C set.
        EXPECT_EQ(rig.sreg(), 0xFDu);
        EXPECT_EQ(rig.cpu.cycles(), 1u + 1u + 1u + 1u + 2u);
    }
    {
        // MUL 0x10 * 0x10 = 0x0100: C=0 (bit 15 clear), Z=0.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x10));
        p.add(encLdi(17, 0x10));
        p.add(encMul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x01u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        // MUL 0 * 0 = 0: Z=1, C=0.
        Rig rig;
        Program p;
        p.add(encMul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 1u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        // MULS (-1) * (-1) = 1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xFF));
        p.add(encLdi(17, 0xFF));
        p.add(encMuls(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x01u);
        EXPECT_EQ(rig.reg(1), 0x00u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        // MULS (-128) * 127 = -16256 = 0xC080: C = 1 (bit 15 of product).
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x7F));
        p.add(encMuls(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x80u);
        EXPECT_EQ(rig.reg(1), 0xC0u);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // MULS (-128) * (-128) = 16384 = 0x4000: C = 0.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x80));
        p.add(encMuls(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x40u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        // MULSU: signed (-128) * unsigned 128 = -16384 = 0xC000.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x80));
        p.add(encMulsu(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0xC0u);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // FMUL: (0xFF * 0xFF) << 1 = 0xFC02, C = pre-shift bit 15 = 1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xFF));
        p.add(encLdi(17, 0xFF));
        p.add(encFmul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x02u);
        EXPECT_EQ(rig.reg(1), 0xFCu);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // FMUL: (0x80 * 0x80) << 1 = 0x8000, C = 0.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x80));
        p.add(encFmul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x80u);
        EXPECT_FLAGS(rig, 0);
    }
    {
        // FMUL 0 * 0xFF = 0: Z=1, C=0.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x00));
        p.add(encLdi(17, 0xFF));
        p.add(encFmul(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x00u);
        EXPECT_FLAGS(rig, F_Z);
    }
    {
        // FMULS: (-64 * 64) = -4096 = 0xF000; << 1 = 0xE000; C=1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xC0));
        p.add(encLdi(17, 0x40));
        p.add(encFmuls(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0xE0u);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // FMULSU: signed (-128) * unsigned 128 = -16384 = 0xC000; << 1 = 0x8000; C=1.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x80));
        p.add(encFmulsu(16, 17));
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, 3u * 2u, 10);
        EXPECT_EQ(rig.reg(0), 0x00u);
        EXPECT_EQ(rig.reg(1), 0x80u);
        EXPECT_FLAGS(rig, F_C);
    }
    {
        // MOV and MOVW.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0x12));
        p.add(encLdi(17, 0x34));
        p.add(encMov(5, 16));
        p.add(encMovw(24, 16)); // r24:r25 = r16:r17
        p.add(encMovw(30, 24)); // r30:r31 = r24:r25
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, spin * 2u, 20);
        EXPECT_EQ(rig.reg(5), 0x12u);
        EXPECT_EQ(rig.reg(24), 0x12u);
        EXPECT_EQ(rig.reg(25), 0x34u);
        EXPECT_EQ(rig.reg(30), 0x12u);
        EXPECT_EQ(rig.reg(31), 0x34u);
        EXPECT_EQ(rig.cpu.cycles(), 5u);
        EXPECT_EQ(rig.sreg(), 0u); // MOV/MOVW do not affect flags
    }
}

void testBranches()
{
    // Every SREG bit: BRBS taken when set, BRBC taken when clear; verify
    // fall-through/skip behavior and taken/not-taken cycle counts.
    for (int s = 0; s < 8; ++s) {
        {
            Program p;
            p.add(encLdi(16, 0));
            p.add(encBset(s));
            p.add(encBrbs(s, 1)); // word2 -> word4
            p.add(encLdi(16, 0xEE));
            p.add(encLdi(16, 0xAA));
            p.add(encRjmp(-1));
            Rig rig;
            rig.load(p);
            rig.step();
            rig.step();
            rig.step(); // taken branch
            EXPECT_EQ(rig.pc(), 4u * 2u);
            EXPECT_EQ(rig.reg(16), 0u);
            EXPECT_EQ(rig.cpu.cycles(), 4u); // 1 + 1 + 2
            rig.step();
            EXPECT_EQ(rig.reg(16), 0xAAu);
        }
        {
            // BRBS not taken when the flag is clear: falls through, 1 cycle.
            Program p;
            p.add(encLdi(16, 0));
            p.add(encBclr(s));
            p.add(encBrbs(s, 1)); // not taken
            p.add(encLdi(16, 0xEE));
            p.add(encLdi(16, 0xAA));
            p.add(encRjmp(-1));
            Rig rig;
            rig.load(p);
            rig.step();
            rig.step();
            rig.step();
            EXPECT_EQ(rig.pc(), 3u * 2u);
            EXPECT_EQ(rig.cpu.cycles(), 3u); // 1 + 1 + 1
            rig.step();
            EXPECT_EQ(rig.reg(16), 0xEEu);
        }
        {
            // BRBC taken when the flag is clear.
            Program p;
            p.add(encLdi(16, 0));
            p.add(encBclr(s));
            p.add(encBrbc(s, 1)); // taken -> word4
            p.add(encLdi(16, 0xEE));
            p.add(encLdi(16, 0xAA));
            p.add(encRjmp(-1));
            Rig rig;
            rig.load(p);
            rig.step();
            rig.step();
            rig.step();
            EXPECT_EQ(rig.pc(), 4u * 2u);
            EXPECT_EQ(rig.cpu.cycles(), 4u);
            rig.step();
            EXPECT_EQ(rig.reg(16), 0xAAu);
        }
        {
            // BRBC not taken when the flag is set.
            Program p;
            p.add(encLdi(16, 0));
            p.add(encBset(s));
            p.add(encBrbc(s, 1)); // not taken
            p.add(encLdi(16, 0xEE));
            p.add(encLdi(16, 0xAA));
            p.add(encRjmp(-1));
            Rig rig;
            rig.load(p);
            rig.step();
            rig.step();
            rig.step();
            EXPECT_EQ(rig.pc(), 3u * 2u);
            EXPECT_EQ(rig.cpu.cycles(), 3u);
            rig.step();
            EXPECT_EQ(rig.reg(16), 0xEEu);
        }
    }

    {
        // Backward branch: sum 1..5 with DEC/BRNE.
        Program p;
        p.add(encLdi(16, 0));
        p.add(encLdi(17, 5));
        const uint32_t loop = p.here();
        p.add(encAdd(16, 17));
        p.add(encDec(17));
        p.brneTo(loop);
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.reg(16), 15u);
        EXPECT_EQ(rig.reg(17), 0u);
        EXPECT_EQ(rig.cpu.cycles(), 21u); // 2 + 4*4 + 3
        EXPECT_TRUE(!rig.cpu.faulted());
    }
    {
        // Signed and unsigned compare branches.
        Program p;
        // 0x80 (-128) < 0x01 (1) signed: BRLT taken.
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x01));
        p.add(encCp(16, 17));
        p.add(encBrbs(4, 1)); // BRLT -> skip 0xEE
        p.add(encLdi(18, 0xEE));
        p.add(encLdi(18, 0x11)); // landed here
        // 0x01 < 0x02 unsigned: BRLO taken.
        p.add(encLdi(16, 0x01));
        p.add(encLdi(17, 0x02));
        p.add(encCp(16, 17));
        p.add(encBrbs(0, 1)); // BRLO -> skip 0xEE
        p.add(encLdi(19, 0xEE));
        p.add(encLdi(19, 0x22));
        // 0x02 >= 0x01 unsigned: BRSH taken.
        p.add(encLdi(16, 0x02));
        p.add(encLdi(17, 0x01));
        p.add(encCp(16, 17));
        p.add(encBrbc(0, 1)); // BRSH -> skip 0xEE
        p.add(encLdi(20, 0xEE));
        p.add(encLdi(20, 0x33));
        // 0x7F >= 0x80 signed: BRGE taken.
        p.add(encLdi(16, 0x7F));
        p.add(encLdi(17, 0x80));
        p.add(encCp(16, 17));
        p.add(encBrbc(4, 1)); // BRGE -> skip 0xEE
        p.add(encLdi(21, 0xEE));
        p.add(encLdi(21, 0x44));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.reg(18), 0x11u);
        EXPECT_EQ(rig.reg(19), 0x22u);
        EXPECT_EQ(rig.reg(20), 0x33u);
        EXPECT_EQ(rig.reg(21), 0x44u);
    }
    {
        // BRNE/BREQ after CP, BRVS/BRVC, BRMI/BRPL, BRHS/BRHC, BRTS/BRTC, BRIE/BRID.
        Program p;
        p.add(encLdi(16, 0x42));
        p.add(encLdi(17, 0x42));
        p.add(encCp(16, 17)); // equal: Z=1
        p.add(encBrbs(1, 1)); // BREQ -> skip
        p.add(encLdi(18, 0xEE));
        p.add(encLdi(18, 0x01));
        // 0x7F + 1 = 0x80: V=1 -> BRVS taken
        p.add(encLdi(16, 0x7F));
        p.add(encLdi(17, 0x01));
        p.add(encAdd(16, 17));
        p.add(encBrbs(3, 1)); // BRVS
        p.add(encLdi(19, 0xEE));
        p.add(encLdi(19, 0x02));
        // 0x80 - 1 = 0x7F: result positive -> BRPL taken
        p.add(encLdi(16, 0x80));
        p.add(encLdi(17, 0x01));
        p.add(encSub(16, 17));
        p.add(encBrbc(2, 1)); // BRPL
        p.add(encLdi(20, 0xEE));
        p.add(encLdi(20, 0x03));
        // 0x10 - 1 = 0x0F: H=1 -> BRHS taken
        p.add(encLdi(16, 0x10));
        p.add(encSubi(16, 0x01));
        p.add(encBrbs(5, 1)); // BRHS
        p.add(encLdi(21, 0xEE));
        p.add(encLdi(21, 0x04));
        // T bit: BST r16,3 with r16=0x08 -> T=1 -> BRTS taken
        p.add(encLdi(16, 0x08));
        p.add(encBst(16, 3));
        p.add(encBrbs(6, 1)); // BRTS
        p.add(encLdi(22, 0xEE));
        p.add(encLdi(22, 0x05));
        // SEI -> BRIE taken; CLI -> BRID taken
        p.add(encSei());
        p.add(encBrbs(7, 1)); // BRIE
        p.add(encLdi(23, 0xEE));
        p.add(encLdi(23, 0x06));
        p.add(encCli());
        p.add(encBrbc(7, 1)); // BRID
        p.add(encLdi(24, 0xEE));
        p.add(encLdi(24, 0x07));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.reg(18), 0x01u);
        EXPECT_EQ(rig.reg(19), 0x02u);
        EXPECT_EQ(rig.reg(20), 0x03u);
        EXPECT_EQ(rig.reg(21), 0x04u);
        EXPECT_EQ(rig.reg(22), 0x05u);
        EXPECT_EQ(rig.reg(23), 0x06u);
        EXPECT_EQ(rig.reg(24), 0x07u);
        EXPECT_TRUE(rig.flag(7) == false); // CLI left I clear
        EXPECT_TRUE(rig.flag(6) == true);  // BST left T set
    }
    {
        // RJMP forward/backward and cycle count.
        Program p;
        p.rjmpTo(3); // word0 -> word3
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0xEE));
        const uint32_t target = p.here(); // word 3
        p.add(encLdi(16, 0x42));
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        EXPECT_EQ(target, 3u);
        Rig rig;
        rig.load(p);
        rig.step(); // RJMP
        EXPECT_EQ(rig.pc(), 6u);
        EXPECT_EQ(rig.cpu.cycles(), 2u);
        rig.step(); // LDI
        EXPECT_EQ(rig.reg(16), 0x42u);
        rig.step(); // RJMP to self
        EXPECT_EQ(rig.pc(), spin * 2u);
        EXPECT_EQ(rig.cpu.cycles(), 5u);
    }
    {
        // JMP absolute (3 cycles) and PC byte addressing after a 2-word op.
        Program p;
        p.jmpTo(4);
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0x42));
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        EXPECT_EQ(rig.pc(), 8u);
        EXPECT_EQ(rig.cpu.cycles(), 3u);
        rig.step();
        EXPECT_EQ(rig.reg(16), 0x42u);
        EXPECT_EQ(rig.pc(), 10u);
        rig.step();
        EXPECT_EQ(rig.pc(), spin * 2u);
    }
    {
        // IJMP via Z.
        Program p;
        p.add(encLdi(30, 5));
        p.add(encLdi(31, 0));
        p.add(encIjmp());
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0xAA));
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        rig.step();
        rig.step();
        EXPECT_EQ(rig.pc(), 10u);
        EXPECT_EQ(rig.cpu.cycles(), 4u); // 1 + 1 + 2
        EXPECT_EQ(rig.reg(16), 0u);
        rig.step();
        EXPECT_EQ(rig.reg(16), 0xAAu);
    }
    {
        // ICALL via Z (3 cycles) and RET (4 cycles).
        Program p;
        p.add(encLdi(30, 5));
        p.add(encLdi(31, 0));
        p.add(encIcall()); // target word 5, return word 3
        p.add(encLdi(16, 0x11));
        p.add(encRjmp(-1));
        p.add(encLdi(17, 0x22));
        p.add(encRet());
        Rig rig;
        rig.load(p);
        rig.step();
        rig.step();
        rig.step(); // ICALL
        EXPECT_EQ(rig.pc(), 10u);
        EXPECT_EQ(rig.cpu.cycles(), 5u); // 1 + 1 + 3
        EXPECT_EQ(rig.sp(), 0x08FDu);
        EXPECT_EQ(rig.bus.data[0x08FF], 0x03u); // low byte of return word 3
        EXPECT_EQ(rig.bus.data[0x08FE], 0x00u); // high byte at lower address
        rig.step(); // LDI r17
        EXPECT_EQ(rig.reg(17), 0x22u);
        rig.step(); // RET
        EXPECT_EQ(rig.pc(), 3u * 2u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.cpu.cycles(), 10u);
        rig.step(); // LDI r16
        EXPECT_EQ(rig.reg(16), 0x11u);
    }
    {
        // EIJMP/EICALL with EIND=0 behave like IJMP/ICALL; EIND=1 faults.
        Program p;
        p.add(encLdi(30, 4));
        p.add(encLdi(31, 0));
        p.add(encEijmp()); // -> word 4
        p.add(encLdi(16, 0xEE));
        p.add(encLdi(16, 0xAA));
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        rig.step();
        rig.step();
        EXPECT_EQ(rig.pc(), 8u);
        EXPECT_EQ(rig.cpu.cycles(), 4u);
        rig.step();
        EXPECT_EQ(rig.reg(16), 0xAAu);

        Program q;
        q.add(encLdi(30, 5));
        q.add(encLdi(31, 0));
        q.add(encEicall()); // target 5, return 3
        q.add(encLdi(16, 0x11));
        q.add(encRjmp(-1));
        q.add(encLdi(17, 0x22));
        q.add(encRet());
        Rig rig2;
        rig2.load(q);
        rig2.step();
        rig2.step();
        rig2.step();
        EXPECT_EQ(rig2.pc(), 10u);
        EXPECT_EQ(rig2.cpu.cycles(), 6u); // 1 + 1 + 4
        rig2.step();
        rig2.step();
        EXPECT_EQ(rig2.pc(), 6u);
        rig2.step();
        EXPECT_EQ(rig2.reg(16), 0x11u);

        // EIND=1 -> target word 0x10000, outside flash.
        Program r;
        r.add(encLdi(30, 0));
        r.add(encLdi(31, 0));
        r.add(encLdi(16, 1));
        r.add(encOut(0x3C, 16)); // EIND = 1
        r.add(encEijmp());
        r.add(encRjmp(-1));
        Rig rig3;
        rig3.load(r);
        for (int i = 0; i < 4; ++i)
            rig3.step();
        EXPECT_EQ(rig3.cpu.cycles(), 4u);
        uint64_t used = rig3.step(); // EIJMP faults
        EXPECT_EQ(used, 0u);
        EXPECT_TRUE(rig3.cpu.faulted());
        EXPECT_CONTAINS(rig3.faultMessage(), "Jump target 0x20000");
        EXPECT_EQ(rig3.pc(), 4u * 2u); // PC remains at the EIJMP
    }
    {
        // RETI sets the I flag and returns.
        Program p;
        p.add(encRcall(2)); // word0 -> target 3, return word 1
        p.add(encLdi(16, 0x33));
        p.add(encRjmp(-1));
        p.add(encReti());
        Rig rig;
        rig.load(p);
        rig.step();
        EXPECT_EQ(rig.pc(), 6u);
        EXPECT_EQ(rig.sp(), 0x08FDu);
        EXPECT_TRUE(!rig.flag(7));
        rig.step(); // RETI
        EXPECT_EQ(rig.pc(), 2u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_TRUE(rig.flag(7));
        EXPECT_EQ(rig.cpu.cycles(), 7u); // 3 + 4
        rig.step();
        EXPECT_EQ(rig.reg(16), 0x33u);
    }
    {
        // BST/BLD copy a bit through the T flag.
        Program p;
        p.add(encLdi(16, 0x08));
        p.add(encBst(16, 3)); // T = 1
        p.add(encLdi(17, 0x00));
        p.add(encBld(17, 5)); // r17 bit 5 = 1 -> 0x20
        p.add(encBst(16, 2)); // T = 0 (bit 2 of 0x08 is clear)
        p.add(encLdi(18, 0xFF));
        p.add(encBld(18, 5)); // clear bit 5 -> 0xDF
        p.add(encBld(18, 0)); // clear bit 0 -> 0xDE
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, spin * 2u);
        EXPECT_EQ(rig.reg(17), 0x20u);
        EXPECT_EQ(rig.reg(18), 0xDEu);
        EXPECT_TRUE(!rig.flag(6)); // T=0
        EXPECT_EQ(rig.cpu.cycles(), 8u); // eight one-cycle instructions
    }
}

void testStackAndCalls()
{
    {
        // PUSH/POP semantics: post-decrement store, pre-increment load.
        Program p;
        p.add(encLdi(16, 0x12));
        p.add(encLdi(17, 0x34));
        p.add(encPush(16));
        p.add(encPush(17));
        p.add(encPop(18));
        p.add(encPop(19));
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step(); // LDI 0x12
        rig.step(); // LDI 0x34
        rig.step(); // PUSH r16
        EXPECT_EQ(rig.sp(), 0x08FEu);
        EXPECT_EQ(rig.bus.data[0x08FF], 0x12u);
        EXPECT_EQ(rig.cpu.cycles(), 4u); // 1+1+2
        rig.step(); // PUSH r17
        EXPECT_EQ(rig.sp(), 0x08FDu);
        EXPECT_EQ(rig.bus.data[0x08FE], 0x34u);
        rig.step(); // POP r18
        EXPECT_EQ(rig.reg(18), 0x34u);
        EXPECT_EQ(rig.sp(), 0x08FEu);
        rig.step(); // POP r19
        EXPECT_EQ(rig.reg(19), 0x12u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.cpu.cycles(), 10u); // 1 + 1 + 2 + 2 + 2 + 2
    }
    {
        // PUSH/POP through an explicit stack pointer.
        Program p;
        p.add(encLdi(16, 0x00));
        p.add(encOut(0x3D, 16)); // SPL = 0x00
        p.add(encLdi(16, 0x03));
        p.add(encOut(0x3E, 16)); // SPH = 0x03 -> SP = 0x0300
        p.add(encLdi(17, 0x42));
        p.add(encPush(17));
        p.add(encPop(18));
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, 7u * 2u, 20);
        EXPECT_EQ(rig.bus.data[0x0300], 0x42u);
        EXPECT_EQ(rig.reg(18), 0x42u);
        EXPECT_EQ(rig.sp(), 0x0300u);
    }
    {
        // RCALL/RET return-address byte order: low byte at higher address.
        Program p;
        p.add(encRcall(2)); // word0 -> target 3, return word 1
        p.add(encLdi(16, 0x11));
        p.add(encRjmp(-1));
        p.add(encLdi(17, 0x22));
        p.add(encRet());
        Rig rig;
        rig.load(p);
        rig.step(); // RCALL
        EXPECT_EQ(rig.pc(), 6u);
        EXPECT_EQ(rig.sp(), 0x08FDu);
        EXPECT_EQ(rig.cpu.cycles(), 3u);
        EXPECT_EQ(rig.bus.data[0x08FF], 0x01u); // LSB of return word 1
        EXPECT_EQ(rig.bus.data[0x08FE], 0x00u); // MSB at lower address
        EXPECT_EQ(rig.bus.data[0x08FD], 0x00u); // untouched
        rig.step(); // LDI r17
        EXPECT_EQ(rig.reg(17), 0x22u);
        rig.step(); // RET
        EXPECT_EQ(rig.pc(), 2u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.cpu.cycles(), 8u); // 3 + 1 + 4
        rig.step(); // LDI r16
        EXPECT_EQ(rig.reg(16), 0x11u);
        EXPECT_TRUE(!rig.cpu.faulted());
    }
    {
        // CALL is 4 cycles and pushes the word address after its second word.
        Program p;
        p.callTo(5); // words 0,1: CALL word 5; return word 2
        p.add(encLdi(16, 0x99));
        p.add(encRjmp(-1));
        p.add(0xFFFF); // word 4: never executed
        p.add(encLdi(17, 0x55));
        p.add(encRet());
        Rig rig;
        rig.load(p);
        rig.step(); // CALL
        EXPECT_EQ(rig.pc(), 10u);
        EXPECT_EQ(rig.cpu.cycles(), 4u);
        EXPECT_EQ(rig.sp(), 0x08FDu);
        EXPECT_EQ(rig.bus.data[0x08FF], 0x02u);
        EXPECT_EQ(rig.bus.data[0x08FE], 0x00u);
        rig.step(); // LDI r17
        EXPECT_EQ(rig.reg(17), 0x55u);
        rig.step(); // RET
        EXPECT_EQ(rig.pc(), 4u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.cpu.cycles(), 9u); // 4 + 1 + 4
        rig.step(); // LDI r16
        EXPECT_EQ(rig.reg(16), 0x99u);
        EXPECT_TRUE(!rig.cpu.faulted());
    }
    {
        // Nested calls with a saved register across the inner call.
        Program p;
        p.add(encLdi(16, 0xAA));
        p.rcallTo(5); // word1 -> sub1 at word 5, return word 2
        p.add(encLdi(19, 0x99));
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        EXPECT_EQ(spin, 3u);
        p.add(encNop()); // word 4 padding
        // sub1 at word 5
        p.add(encPush(16));
        p.add(encLdi(16, 0x55));
        p.rcallTo(10); // word7 -> sub2 at word 10, return word 8
        p.add(encPop(16));
        p.add(encRet());
        // sub2 at word 10
        p.add(encLdi(18, 0x77));
        p.add(encRet());
        Rig rig;
        rig.load(p);
        runToPc(rig, spin * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0xAAu);
        EXPECT_EQ(rig.reg(18), 0x77u);
        EXPECT_EQ(rig.reg(19), 0x99u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.cpu.cycles(), 22u);
    }
}

void testLoadStore()
{
    {
        // LD forms with X, Y, Z and displacement addressing.
        Rig rig;
        rig.bus.data[0x0200] = 0x11;
        rig.bus.data[0x0201] = 0x22;
        rig.bus.data[0x0202] = 0x33;
        rig.bus.data[0x0210] = 0x50;
        rig.bus.data[0x0211] = 0x51;
        rig.bus.data[0x0218] = 0x58;
        rig.bus.data[0x0220] = 0x60;
        rig.bus.data[0x024F] = 0x6F;
        rig.bus.data[0x0300] = 0x70;
        rig.bus.data[0x0301] = 0x71;
        rig.bus.data[0x0310] = 0x80;
        rig.bus.data[0x0320] = 0x90;
        Program p;
        p.add(encLdi(26, 0x00));
        p.add(encLdi(27, 0x02)); // X = 0x0200
        p.add(encLdi(28, 0x10));
        p.add(encLdi(29, 0x02)); // Y = 0x0210
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x03)); // Z = 0x0300
        p.add(encLdX(16));       // 0x11
        p.add(encLdXp(17));      // 0x11, X=0x0201
        p.add(encLdXp(18));      // 0x22, X=0x0202
        p.add(encLdmX(19));      // X=0x0201, 0x22
        p.add(encLdY(20));       // 0x50
        p.add(encLdYp(21));      // 0x50, Y=0x0211
        p.add(encLdmY(22));      // Y=0x0210, 0x50
        p.add(encLdZ(23));       // 0x70
        p.add(encLdZp(24));      // 0x70, Z=0x0301
        p.add(encLdmZ(25));      // Z=0x0300, 0x70
        p.add(encLddY(0, 1));    // 0x51
        p.add(encLddY(1, 8));    // 0x58
        p.add(encLddY(2, 16));   // 0x60
        p.add(encLddY(3, 63));   // 0x6F
        p.add(encLddZ(4, 16));   // 0x80
        p.add(encLddZ(5, 32));   // 0x90
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0x11u);
        EXPECT_EQ(rig.reg(17), 0x11u);
        EXPECT_EQ(rig.reg(18), 0x22u);
        EXPECT_EQ(rig.reg(19), 0x22u);
        EXPECT_EQ(rig.reg(20), 0x50u);
        EXPECT_EQ(rig.reg(21), 0x50u);
        EXPECT_EQ(rig.reg(22), 0x50u);
        EXPECT_EQ(rig.reg(23), 0x70u);
        EXPECT_EQ(rig.reg(24), 0x70u);
        EXPECT_EQ(rig.reg(25), 0x70u);
        EXPECT_EQ(rig.reg(0), 0x51u);
        EXPECT_EQ(rig.reg(1), 0x58u);
        EXPECT_EQ(rig.reg(2), 0x60u);
        EXPECT_EQ(rig.reg(3), 0x6Fu);
        EXPECT_EQ(rig.reg(4), 0x80u);
        EXPECT_EQ(rig.reg(5), 0x90u);
        EXPECT_EQ(rig.reg(26), 0x01u); // X = 0x0201
        EXPECT_EQ(rig.reg(27), 0x02u);
        EXPECT_EQ(rig.reg(28), 0x10u); // Y = 0x0210
        EXPECT_EQ(rig.reg(29), 0x02u);
        EXPECT_EQ(rig.reg(30), 0x00u); // Z = 0x0300
        EXPECT_EQ(rig.reg(31), 0x03u);
    }
    {
        // ST / STD forms and pointer updates.
        Rig rig;
        Program p;
        p.add(encLdi(26, 0x10));
        p.add(encLdi(27, 0x04)); // X = 0x0410
        p.add(encLdi(28, 0x20));
        p.add(encLdi(29, 0x04)); // Y = 0x0420
        p.add(encLdi(30, 0x30));
        p.add(encLdi(31, 0x04)); // Z = 0x0430
        p.add(encLdi(16, 0xA1));
        p.add(encStX(16));       // [0x0410] = 0xA1
        p.add(encStXp(16));      // [0x0410] = 0xA1, X=0x0411
        p.add(encLdi(16, 0xA2));
        p.add(encStXp(16));      // [0x0411] = 0xA2, X=0x0412
        p.add(encLdi(16, 0xA3));
        p.add(encStmX(16));      // X=0x0411, [0x0411] = 0xA3
        p.add(encLdi(16, 0xB1));
        p.add(encStY(16));       // [0x0420] = 0xB1
        p.add(encStYp(16));      // [0x0420] = 0xB1, Y=0x0421
        p.add(encLdi(16, 0xB2));
        p.add(encStmY(16));      // Y=0x0420, [0x0420] = 0xB2
        p.add(encLdi(16, 0xC1));
        p.add(encStZ(16));       // [0x0430] = 0xC1
        p.add(encStZp(16));      // [0x0430] = 0xC1, Z=0x0431
        p.add(encLdi(16, 0xC2));
        p.add(encStmZ(16));      // Z=0x0430, [0x0430] = 0xC2
        p.add(encLdi(16, 0xD1));
        p.add(encStdY(16, 5));   // [0x0425] = 0xD1
        p.add(encLdi(16, 0xD2));
        p.add(encStdY(16, 63));  // [0x045F] = 0xD2
        p.add(encLdi(16, 0xD3));
        p.add(encStdZ(16, 32));  // [0x0450] = 0xD3
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.bus.data[0x0410], 0xA1u);
        EXPECT_EQ(rig.bus.data[0x0411], 0xA3u);
        EXPECT_EQ(rig.bus.data[0x0420], 0xB2u);
        EXPECT_EQ(rig.bus.data[0x0425], 0xD1u);
        EXPECT_EQ(rig.bus.data[0x045F], 0xD2u);
        EXPECT_EQ(rig.bus.data[0x0450], 0xD3u);
        EXPECT_EQ(rig.reg(26), 0x11u); // X = 0x0411
        EXPECT_EQ(rig.reg(27), 0x04u);
        EXPECT_EQ(rig.reg(28), 0x20u); // Y = 0x0420
        EXPECT_EQ(rig.reg(29), 0x04u);
        EXPECT_EQ(rig.reg(30), 0x30u); // Z = 0x0430
        EXPECT_EQ(rig.reg(31), 0x04u);
    }
    {
        // 16-bit pointer wrap-around and data-space view of registers.
        Rig rig;
        rig.bus.data[0xFFFF] = 0x5C;
        Program p;
        p.add(encLdi(26, 0xFF));
        p.add(encLdi(27, 0xFF)); // X = 0xFFFF
        p.add(encLdXp(16));      // r16 = [0xFFFF] = 0x5C, X = 0x0000
        p.add(encLdi(17, 0x77));
        p.add(encStmX(17));      // X = 0xFFFF, [0xFFFF] = 0x77
        p.add(encLdi(26, 0x1A));
        p.add(encLdi(27, 0x00)); // X = 0x001A (r26)
        p.add(encLdi(18, 0x00));
        p.add(encLdX(18));       // reads r26 -> 0x1A
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0x5Cu);
        EXPECT_EQ(rig.bus.data[0xFFFF], 0x77u);
        EXPECT_EQ(rig.reg(26), 0x1Au);
        EXPECT_EQ(rig.reg(18), 0x1Au);
        EXPECT_EQ(rig.reg(27), 0x00u);
    }
    {
        // LD/ST/LDD/STD are each 2 cycles.
        Rig rig;
        Program p;
        p.add(encLdX(16));
        p.add(encStX(16));
        p.add(encLddY(16, 3));
        p.add(encStdZ(16, 4));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.cpu.cycles(), 8u);
    }
    {
        // XCH/LAS/LAC/LAT use the Z pointer (decoded for completeness; the
        // ATmega328P itself does not implement them).
        Rig rig;
        rig.bus.data[0x0200] = 0x0F;
        Program p;
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x02)); // Z = 0x0200
        p.add(encLdi(16, 0xF0));
        p.add(static_cast<uint16_t>(0x9204 | (16 << 4))); // XCH r16, Z
        p.add(encLdi(17, 0x03));
        p.add(static_cast<uint16_t>(0x9205 | (17 << 4))); // LAS r17, Z
        p.add(encLdi(18, 0x0F));
        p.add(static_cast<uint16_t>(0x9206 | (18 << 4))); // LAC r18, Z
        p.add(encLdi(19, 0x55));
        p.add(static_cast<uint16_t>(0x9207 | (19 << 4))); // LAT r19, Z
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, spin * 2u);
        EXPECT_EQ(rig.reg(16), 0x0Fu);
        EXPECT_EQ(rig.reg(17), 0xF0u);
        EXPECT_EQ(rig.reg(18), 0xF3u);
        EXPECT_EQ(rig.reg(19), 0xF0u);
        EXPECT_EQ(rig.bus.data[0x0200], 0xA5u);
        EXPECT_EQ(rig.cpu.cycles(), 14u);
    }
}

void testLdsSts()
{
    Rig rig;
    Program p;
    p.add(encLdi(16, 0x12));
    p.sts(16, 0x0100);
    p.lds(17, 0x0100);
    p.add(encLdi(16, 0x34));
    p.sts(16, 0x08FF);
    p.lds(18, 0x08FF);
    p.add(encLdi(16, 0x56));
    p.sts(16, 0x0025); // GPIO PORTB through its data-space address
    p.lds(19, 0x0025);
    p.add(encLdi(16, 0x78));
    p.sts(16, 0x1234); // forwarded to the bus, no fault
    p.lds(20, 0x1234);
    p.add(encLdi(16, 0x9A));
    p.add(encMov(5, 16));
    p.lds(21, 0x0005); // LDS reads the register file at 0x0000-0x001F
    p.add(encLdi(16, 0xBC));
    p.sts(16, 0x0006); // STS writes r6
    const uint32_t done = p.here();
    p.add(encRjmp(-1));

    rig.load(p);
    rig.step(); // LDI
    rig.step(); // STS
    EXPECT_EQ(rig.pc(), 3u * 2u); // STS is 2 words; next word is index 3
    EXPECT_EQ(rig.cpu.cycles(), 3u); // 1 + 2
    runToPc(rig, done * 2u);
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_EQ(rig.reg(17), 0x12u);
    EXPECT_EQ(rig.bus.data[0x0100], 0x12u);
    EXPECT_EQ(rig.reg(18), 0x34u);
    EXPECT_EQ(rig.bus.data[0x08FF], 0x34u);
    EXPECT_EQ(rig.reg(19), 0x56u);
    EXPECT_EQ(rig.bus.data[0x0025], 0x56u);
    EXPECT_EQ(rig.reg(20), 0x78u);
    EXPECT_EQ(rig.bus.data[0x1234], 0x78u);
    EXPECT_EQ(rig.reg(5), 0x9Au);
    EXPECT_EQ(rig.reg(21), 0x9Au);
    EXPECT_EQ(rig.reg(6), 0xBCu);
    EXPECT_EQ(rig.bus.data[0x0006], 0u); // register writes are not forwarded
}

void testLpmElpm()
{
    {
        Rig rig;
        rig.bus.putFlashByte(0x0100, 0x11);
        rig.bus.putFlashByte(0x0101, 0x22);
        rig.bus.putFlashByte(0x0102, 0x33);
        rig.bus.putFlashByte(0x0200, 0x41);
        rig.bus.putFlashByte(0x0201, 0x42);
        rig.bus.putFlashByte(0x0202, 0x43);
        rig.bus.putFlashByte(0x0203, 0x00);
        Program p;
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x01)); // Z = 0x0100 (byte address)
        p.add(encLpm(2));        // r2 = flash[0x0100] = 0x11, Z unchanged
        p.add(encLpmInc(17));    // r17 = flash[0x0100] = 0x11, Z = 0x0101
        p.add(encLpmInc(18));    // r18 = flash[0x0101] = 0x22, Z = 0x0102
        p.add(encLpmR0());       // r0 = flash[0x0102] = 0x33
        p.add(encLpm(19));       // 0x33
        p.add(encLdi(30, 0x01));
        p.add(encLdi(31, 0x01)); // Z = 0x0101 (odd byte address)
        p.add(encLpm(20));       // 0x22
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x02)); // Z = 0x0200
        p.add(encLpmInc(21));    // 0x41
        p.add(encLpmInc(22));    // 0x42
        p.add(encLpmInc(23));    // 0x43
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x01)); // Z = 0x0100
        p.add(encElpm(24));      // RAMPZ=0 -> 0x11
        p.add(encLdi(16, 0x00));
        p.add(encOut(0x3B, 16)); // RAMPZ = 0
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x02));
        p.add(encElpmInc(25));   // 0x41, Z = 0x0201
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(2), 0x11u);
        EXPECT_EQ(rig.reg(17), 0x11u);
        EXPECT_EQ(rig.reg(18), 0x22u);
        EXPECT_EQ(rig.reg(0), 0x33u);
        EXPECT_EQ(rig.reg(19), 0x33u);
        EXPECT_EQ(rig.reg(20), 0x22u);
        EXPECT_EQ(rig.reg(21), 0x41u);
        EXPECT_EQ(rig.reg(22), 0x42u);
        EXPECT_EQ(rig.reg(23), 0x43u);
        EXPECT_EQ(rig.reg(24), 0x11u);
        EXPECT_EQ(rig.reg(25), 0x41u);
        EXPECT_EQ(rig.reg(30), 0x01u);
        EXPECT_EQ(rig.reg(31), 0x02u);
    }
    {
        // LPM cycle count is 3 (AVRe).
        Rig rig;
        Program p;
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x01));
        p.add(encLpm(16));
        const uint32_t after = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, after * 2u);
        EXPECT_EQ(rig.cpu.cycles(), 5u); // 1 + 1 + 3
        EXPECT_EQ(rig.pc(), after * 2u);
    }
    {
        // ELPM with R0 implied (Z pointer, RAMPZ=0).
        Rig rig;
        rig.bus.putFlashByte(0x0200, 0x41);
        Program p;
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x02));
        p.add(encElpmR0());
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, spin * 2u);
        EXPECT_EQ(rig.reg(0), 0x41u);
        EXPECT_EQ(rig.cpu.cycles(), 5u); // 1 + 1 + 3
    }
    {
        // LPM Z+ at the last valid flash byte 0x7FFF advances Z to 0x8000.
        Rig rig;
        rig.bus.putFlashByte(0x7FFF, 0x7E);
        Program p;
        p.add(encLdi(30, 0xFF));
        p.add(encLdi(31, 0x7F)); // Z = 0x7FFF
        p.add(encLpmInc(16));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0x7Eu);
        EXPECT_EQ(rig.reg(30), 0x00u);
        EXPECT_EQ(rig.reg(31), 0x80u);
    }
    {
        // ELPM with RAMPZ=1 addresses 0x10000, outside the 32 KiB flash.
        Rig rig;
        rig.bus.putFlashByte(0x0100, 0x11);
        Program p;
        p.add(encLdi(16, 0x01));
        p.add(encOut(0x3B, 16)); // RAMPZ = 1
        p.add(encIn(18, 0x3B));  // read back RAMPZ
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x00)); // Z = 0x0000 -> byte address 0x10000
        p.add(encElpm(17));      // fault
        p.add(encRjmp(-1));
        rig.load(p);
        for (int i = 0; i < 5; ++i)
            rig.step();
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(18), 1u);
        EXPECT_EQ(rig.cpu.cycles(), 5u); // LDI + OUT + IN + LDI + LDI
        const uint64_t used = rig.step(); // ELPM faults
        EXPECT_EQ(used, 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_CONTAINS(rig.faultMessage(), "0x10000");
        EXPECT_CONTAINS(rig.faultMessage(), "outside the 32 KiB flash");
        EXPECT_EQ(rig.pc(), 5u * 2u); // PC remains at the faulting ELPM
    }
    {
        // LPM at 0x7FFF is valid; LPM at 0x8000 faults without charging cycles.
        Rig rig;
        rig.bus.putFlashByte(0x7FFF, 0x7E);
        Program p;
        p.add(encLdi(30, 0xFF));
        p.add(encLdi(31, 0x7F));
        p.add(encLpm(16));
        p.add(encLdi(30, 0x00));
        p.add(encLdi(31, 0x80));
        p.add(encLpm(17)); // fault
        p.add(encRjmp(-1));
        rig.load(p);
        for (int i = 0; i < 3; ++i)
            rig.step();
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0x7Eu);
        EXPECT_EQ(rig.cpu.cycles(), 5u);
        rig.step(); // LDI r30
        rig.step(); // LDI r31
        const uint64_t used = rig.step();
        EXPECT_EQ(used, 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_CONTAINS(rig.faultMessage(), "0x8000");
        EXPECT_CONTAINS(rig.faultMessage(), "outside the 32 KiB flash");
        EXPECT_EQ(rig.pc(), 5u * 2u); // PC remains at the LPM at word 5
    }
}

void testSkipInstructions()
{
    {
        // CPSE equal: skips one-word instruction for 2 cycles.
        Program p;
        p.add(encLdi(16, 5));
        p.add(encLdi(17, 5));
        p.add(encCpse(16, 17));
        p.add(encLdi(18, 0xEE));
        p.add(encLdi(19, 0xAA));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        rig.step();
        const uint64_t used = rig.step();
        EXPECT_EQ(used, 2u);
        EXPECT_EQ(rig.pc(), 4u * 2u);
        EXPECT_EQ(rig.reg(18), 0u);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.reg(18), 0u);
        EXPECT_EQ(rig.reg(19), 0xAAu);
        EXPECT_EQ(rig.cpu.cycles(), 1u + 1u + 2u + 1u);
    }
    {
        // CPSE equal skipping a two-word LDS: 3 cycles.
        Rig rig;
        rig.bus.data[0x0100] = 0x77;
        Program p;
        p.add(encLdi(16, 5));
        p.add(encLdi(17, 5));
        p.add(encCpse(16, 17));
        p.lds(18, 0x0100); // skipped (words 3,4)
        p.add(encLdi(19, 0xAA)); // word 5
        p.add(encRjmp(-1));
        rig.load(p);
        rig.step();
        rig.step();
        const uint64_t used = rig.step();
        EXPECT_EQ(used, 3u);
        EXPECT_EQ(rig.pc(), 5u * 2u);
        EXPECT_EQ(rig.reg(18), 0u);
        rig.step();
        EXPECT_EQ(rig.reg(19), 0xAAu);
        EXPECT_EQ(rig.reg(18), 0u);
    }
    {
        // CPSE not equal: 1 cycle, no skip.
        Program p;
        p.add(encLdi(16, 5));
        p.add(encLdi(17, 6));
        p.add(encCpse(16, 17));
        p.add(encLdi(18, 0xEE));
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        rig.step();
        const uint64_t used = rig.step();
        EXPECT_EQ(used, 1u);
        EXPECT_EQ(rig.pc(), 3u * 2u);
        runToPc(rig, done * 2u);
        EXPECT_EQ(rig.reg(18), 0xEEu);
    }
    {
        // SBRC/SBRS: 1 cycle when not skipping, 2 when skipping a one-word
        // instruction, and 3 when skipping a two-word LDS or JMP.
        Rig rig;
        rig.bus.data[0x0100] = 0x77;
        Program p;
        p.add(encLdi(16, 0x04)); // 0
        p.add(encSbrc(16, 2));   // 1: set -> no skip
        p.add(encLdi(17, 0x11)); // 2
        p.add(encSbrc(16, 3));   // 3: clear -> skip word 4
        p.add(encLdi(18, 0xEE)); // 4 skipped
        p.add(encSbrc(16, 3));   // 5: clear -> skip words 6,7 (LDS)
        p.lds(19, 0x0100);        // 6,7 skipped
        p.add(encLdi(20, 0x33)); // 8
        p.add(encSbrs(16, 2));   // 9: set -> skip word 10
        p.add(encLdi(21, 0xEE)); // 10 skipped
        p.add(encSbrs(16, 3));   // 11: clear -> no skip
        p.add(encLdi(22, 0x44)); // 12
        p.add(encSbrs(16, 2));   // 13: set -> skip JMP words 14,15
        p.jmpTo(16);              // 14,15 skipped
        p.add(encLdi(23, 0x55)); // 16
        const uint32_t done = p.here(); // 17
        p.add(encRjmp(-1));      // 17
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(17), 0x11u);
        EXPECT_EQ(rig.reg(18), 0x00u);
        EXPECT_EQ(rig.reg(19), 0x00u);
        EXPECT_EQ(rig.reg(20), 0x33u);
        EXPECT_EQ(rig.reg(21), 0x00u);
        EXPECT_EQ(rig.reg(22), 0x44u);
        EXPECT_EQ(rig.reg(23), 0x55u);
        // 1 (LDI) + 1 + 1 + 2 + 3 + 1 + 2 + 1 + 1 + 3 + 1 = 17
        // (the spin RJMP at word 17 is not executed by runToPc).
        EXPECT_EQ(rig.cpu.cycles(), 17u);
    }
    {
        // SBIC/SBIS: I/O address 0x05 (data 0x25) with bit 2 set.
        Rig rig;
        rig.bus.data[0x0025] = 0x04;
        Program p;
        p.add(encSbic(0x05, 2)); // 0: bit set -> no skip (1)
        p.add(encLdi(16, 0x11)); // 1
        p.add(encSbic(0x05, 3)); // 2: bit clear -> skip word 3 (2)
        p.add(encLdi(17, 0xEE)); // 3 skipped
        p.add(encSbis(0x05, 2)); // 4: bit set -> skip word 5 (2)
        p.add(encLdi(18, 0xEE)); // 5 skipped
        p.add(encSbis(0x05, 3)); // 6: bit clear -> no skip (1)
        p.add(encLdi(19, 0x22)); // 7
        p.add(encSbic(0x05, 3)); // 8: bit clear -> skip LDS words 9,10 (3)
        p.lds(20, 0x0100);        // 9,10 skipped
        const uint32_t done = p.here(); // 11
        p.add(encRjmp(-1));      // 11
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(16), 0x11u);
        EXPECT_EQ(rig.reg(17), 0x00u);
        EXPECT_EQ(rig.reg(18), 0x00u);
        EXPECT_EQ(rig.reg(19), 0x22u);
        EXPECT_EQ(rig.reg(20), 0x00u);
        EXPECT_EQ(rig.cpu.cycles(), 11u); // 1+1+2+2+1+1+3
    }
}

void testCycleAccounting()
{
    struct Case {
        const char* name;
        std::vector<uint16_t> words;
        uint64_t expected;
    };
    const std::vector<Case> cases = {
        {"NOP", {encNop()}, 1},
        {"LDI", {encLdi(16, 1)}, 1},
        {"MOV", {encMov(0, 0)}, 1},
        {"MOVW", {encMovw(0, 0)}, 1},
        {"ADD", {encAdd(0, 0)}, 1},
        {"ADC", {encAdc(0, 0)}, 1},
        {"SUB", {encSub(0, 0)}, 1},
        {"SBC", {encSbc(0, 0)}, 1},
        {"AND", {encAnd(0, 0)}, 1},
        {"OR", {encOr(0, 0)}, 1},
        {"EOR", {encEor(0, 0)}, 1},
        {"CP", {encCp(0, 0)}, 1},
        {"CPC", {encCpc(0, 0)}, 1},
        {"CPI", {encCpi(16, 0)}, 1},
        {"ANDI", {encAndi(16, 0)}, 1},
        {"ORI", {encOri(16, 0)}, 1},
        {"SUBI", {encSubi(16, 0)}, 1},
        {"SBCI", {encSbci(16, 0)}, 1},
        {"COM", {encCom(0)}, 1},
        {"NEG", {encNeg(0)}, 1},
        {"SWAP", {encSwap(0)}, 1},
        {"INC", {encInc(0)}, 1},
        {"DEC", {encDec(0)}, 1},
        {"ASR", {encAsr(0)}, 1},
        {"LSR", {encLsr(0)}, 1},
        {"ROR", {encRor(0)}, 1},
        {"MUL", {encMul(0, 0)}, 2},
        {"MULS", {encMuls(16, 16)}, 2},
        {"FMUL", {encFmul(16, 16)}, 2},
        {"ADIW", {encAdiw(24, 1)}, 2},
        {"SBIW", {encSbiw(24, 1)}, 2},
        {"SBI", {encSbi(5, 0)}, 2},
        {"CBI", {encCbi(5, 0)}, 2},
        {"IN", {encIn(16, 5)}, 1},
        {"OUT", {encOut(5, 16)}, 1},
        {"LDS", {encLds(16), 0x0100}, 2},
        {"STS", {encSts(16), 0x0100}, 2},
        {"LD X", {encLdX(16)}, 2},
        {"LD X+", {encLdXp(16)}, 2},
        {"LD -X", {encLdmX(16)}, 2},
        {"ST X", {encStX(16)}, 2},
        {"LD Y+", {encLdYp(16)}, 2},
        {"ST Z+", {encStZp(16)}, 2},
        {"LDD Y+q", {encLddY(16, 5)}, 2},
        {"STD Z+q", {encStdZ(16, 5)}, 2},
        {"PUSH", {encPush(16)}, 2},
        {"POP", {encPop(16)}, 2},
        {"LPM", {encLpm(16)}, 3},
        {"LPM R0", {encLpmR0()}, 3},
        {"ELPM", {encElpm(16)}, 3},
        {"WDR", {encWdr()}, 1},
        {"RJMP", {encRjmp(0)}, 2},
        {"JMP", {encJmpWord0(0), 0x0000}, 3},
        {"CALL", {encCallWord0(0), 0x0000}, 4},
        {"RCALL", {encRcall(0)}, 3},
        {"ICALL", {encIcall()}, 3},
        {"RET", {encRet()}, 4},
        {"RETI", {encReti()}, 4},
        {"CPSE skip 1-word", {encCpse(0, 0), encNop()}, 2},
        {"CPSE skip 2-word", {encCpse(0, 0), encLds(16), 0x0100}, 3},
        {"SBRC skip", {encSbrc(0, 0), encNop()}, 2},
        {"SBRS no skip", {encSbrs(0, 0), encNop()}, 1},
        {"SBIC skip", {encSbic(5, 0), encNop()}, 2},
        {"SBIS no skip", {encSbis(5, 0), encNop()}, 1},
        {"SBIC skip 2-word", {encSbic(5, 0), encLds(16), 0x0100}, 3},
    };
    for (const Case& c : cases) {
        Rig rig;
        rig.load(c.words);
        const uint64_t used = rig.cpu.run(1);
        const uint64_t delta = rig.cpu.cycles();
        const std::string label = std::string("cycles for ") + c.name;
        ++g_checks;
        if (used != c.expected || delta != c.expected) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "used=%llu cycles=%llu expected=%llu",
                          static_cast<unsigned long long>(used),
                          static_cast<unsigned long long>(delta),
                          static_cast<unsigned long long>(c.expected));
            reportFailure(__FILE__, __LINE__, label.c_str(), buf);
        }
        if (rig.cpu.faulted()) {
            reportFailure(__FILE__, __LINE__, label.c_str(), "unexpected fault: " + rig.faultMessage().toStdString());
        }
    }
    {
        // BRBS taken (2) vs not taken (1).
        Program p;
        p.add(encSec());
        p.add(encBrbs(0, 0)); // taken (target is next instruction)
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step();
        EXPECT_EQ(rig.cpu.run(1), 2u);
        EXPECT_EQ(rig.cpu.cycles(), 3u);
        EXPECT_EQ(rig.pc(), 4u);
    }
    {
        // CPSE with unequal operands: 1 cycle, no skip.
        Program p;
        p.add(encLdi(16, 1));
        p.add(encCpse(0, 16));
        p.add(encNop());
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        rig.step(); // LDI
        EXPECT_EQ(rig.cpu.run(1), 1u);
        EXPECT_EQ(rig.pc(), 2u * 2u);
        EXPECT_EQ(rig.cpu.cycles(), 2u);
        runToPc(rig, spin * 2u);
        EXPECT_EQ(rig.cpu.cycles(), 3u); // NOP executed (1) before the spin RJMP
    }
    {
        // Budget: run(0) is a no-op.
        Rig rig;
        rig.load({encNop(), encNop()});
        EXPECT_EQ(rig.cpu.run(0), 0u);
        EXPECT_EQ(rig.cpu.cycles(), 0u);
        EXPECT_EQ(rig.pc(), 0u);
    }
    {
        // Budget: multiple calls accumulate exactly; overshoot on a 2-cycle op.
        Program p;
        for (int i = 0; i < 12; ++i)
            p.add(encNop());
        Rig rig;
        rig.load(p);
        EXPECT_EQ(rig.cpu.run(5), 5u);
        EXPECT_EQ(rig.cpu.cycles(), 5u);
        EXPECT_EQ(rig.pc(), 10u);
        EXPECT_EQ(rig.cpu.run(3), 3u);
        EXPECT_EQ(rig.cpu.cycles(), 8u);
        EXPECT_EQ(rig.pc(), 16u);
        EXPECT_EQ(rig.cpu.run(4), 4u);
        EXPECT_EQ(rig.cpu.cycles(), 12u);
        EXPECT_EQ(rig.pc(), 24u);

        Rig overshoot;
        overshoot.load({encMul(0, 0), encNop(), encNop()});
        EXPECT_EQ(overshoot.cpu.run(1), 2u); // MUL takes 2 cycles, overshoots by 1
        EXPECT_EQ(overshoot.cpu.cycles(), 2u);
        EXPECT_EQ(overshoot.pc(), 2u);
        EXPECT_EQ(overshoot.cpu.run(1), 1u); // next call runs one NOP
        EXPECT_EQ(overshoot.cpu.cycles(), 3u);
    }
    {
        // Running off the end of a NOP sled faults at the first erased word.
        Program p;
        for (int i = 0; i < 20; ++i)
            p.add(encNop());
        Rig rig;
        rig.load(p);
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 20u);
        EXPECT_EQ(rig.cpu.cycles(), 20u);
        EXPECT_EQ(rig.pc(), 20u * 2u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_CONTAINS(rig.faultMessage(), "Illegal or unsupported opcode 0xffff");
        EXPECT_CONTAINS(rig.faultMessage(), "PC 0x0028");
        EXPECT_EQ(rig.cpu.run(100), 0u);
    }
    {
        // Deterministic cycle counts and state across reset/replay.
        Program p;
        p.add(encLdi(16, 0));
        p.add(encLdi(17, 10));
        const uint32_t loop = p.here();
        p.add(encAdd(16, 17));
        p.add(encDec(17));
        p.brneTo(loop);
        const uint32_t spin = p.here();
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        runToPc(rig, spin * 2u);
        const uint64_t first = rig.cpu.cycles();
        const uint32_t firstPc = rig.pc();
        const uint32_t firstSum = rig.reg(16);
        rig.reset();
        runToPc(rig, spin * 2u);
        const uint64_t second = rig.cpu.cycles();
        EXPECT_EQ(first, second);
        EXPECT_EQ(rig.pc(), firstPc);
        EXPECT_EQ(rig.reg(16), firstSum);
        EXPECT_EQ(firstSum, 55u);
        EXPECT_EQ(firstPc, spin * 2u);
        // 2 (LDIs) + 10 iterations of ADD/DEC/BRNE (9*4 + 3) = 41.
        EXPECT_EQ(first, 41u);
    }
}

void testHalting()
{
    {
        // SLEEP halts and consumes the remaining cycle budget.
        Program p;
        p.add(encNop());
        p.add(encSleep());
        p.add(encNop());
        p.add(encNop());
        Rig rig;
        rig.load(p);
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 100u);
        EXPECT_EQ(rig.cpu.cycles(), 100u);
        EXPECT_TRUE(rig.cpu.halted());
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 2u * 2u); // PC advanced past SLEEP
        EXPECT_EQ(rig.cpu.run(50), 0u);
        EXPECT_EQ(rig.cpu.cycles(), 100u);
        rig.reset();
        EXPECT_TRUE(!rig.cpu.halted());
        EXPECT_EQ(rig.cpu.cycles(), 0u);
        EXPECT_EQ(rig.pc(), 0u);
    }
    {
        // SLEEP as the first instruction: run(1) charges 1 cycle and HALTS.
        Rig rig;
        rig.load({encSleep(), encNop()});
        EXPECT_EQ(rig.cpu.run(1), 1u);
        EXPECT_TRUE(rig.cpu.halted());
        EXPECT_EQ(rig.pc(), 2u);
    }
    {
        // BREAK halts gracefully (not a fault) and consumes the budget.
        Program p;
        p.add(encNop());
        p.add(encBreak());
        p.add(encNop());
        Rig rig;
        rig.load(p);
        const uint64_t used = rig.cpu.run(10);
        EXPECT_EQ(used, 10u);
        EXPECT_EQ(rig.cpu.cycles(), 10u);
        EXPECT_TRUE(rig.cpu.halted());
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 2u * 2u);
        EXPECT_EQ(rig.cpu.run(5), 0u);
    }
}

void testFaultHandling()
{
    {
        // Illegal opcode after one valid instruction.
        Rig rig;
        rig.load({encNop(), 0xFFFF, encNop()});
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 1u);
        EXPECT_EQ(rig.cpu.cycles(), 1u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 2u); // PC remains at the faulting word
        EXPECT_CONTAINS(rig.faultMessage(), "Illegal or unsupported opcode 0xffff");
        EXPECT_CONTAINS(rig.faultMessage(), "PC 0x0002");
        EXPECT_EQ(rig.cpu.run(100), 0u);
        EXPECT_EQ(rig.cpu.cycles(), 1u);
        const QVariantMap state = rig.cpu.debugState();
        EXPECT_TRUE(state.value(QStringLiteral("faulted")).toBool());
        EXPECT_TRUE(!state.value(QStringLiteral("fault_message")).toString().isEmpty());
        EXPECT_EQ(state.value(QStringLiteral("pc")).toUInt(), 2u);
    }
    {
        // Undefined opcode space (0x0001) is illegal too.
        Rig rig;
        rig.load({0x0001u});
        EXPECT_EQ(rig.cpu.run(10), 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_CONTAINS(rig.faultMessage(), "0x0001");
    }
    {
        // SPM and DES fault as unsupported instructions without charging cycles.
        Rig rig;
        rig.load({encSpm()});
        EXPECT_EQ(rig.cpu.run(10), 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_CONTAINS(rig.faultMessage(), "SPM");
        EXPECT_CONTAINS(rig.faultMessage(), "PC 0x0000");
        EXPECT_EQ(rig.pc(), 0u);

        Rig rig2;
        rig2.load({encSpmZ()});
        EXPECT_EQ(rig2.cpu.run(10), 0u);
        EXPECT_TRUE(rig2.cpu.faulted());
        EXPECT_CONTAINS(rig2.faultMessage(), "SPM");

        Rig rig3;
        rig3.load({encDes()});
        EXPECT_EQ(rig3.cpu.run(10), 0u);
        EXPECT_TRUE(rig3.cpu.faulted());
        EXPECT_CONTAINS(rig3.faultMessage(), "DES");
        EXPECT_EQ(rig3.pc(), 0u);
    }
    {
        // Falling off the end of flash: PC reaches 0x4000 words -> fault.
        Rig rig;
        rig.bus.loadProgram({encJmpWord0(0x3FFF), 0x3FFFu});
        rig.bus.putFlashByte(0x3FFF * 2, 0x00); // NOP at the last word
        rig.bus.putFlashByte(0x3FFF * 2 + 1, 0x00);
        rig.cpu.reset(rig.bus);
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 4u); // JMP (3) + NOP (1)
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0x8000u);
        EXPECT_CONTAINS(rig.faultMessage(), "Program counter 0x8000");
        EXPECT_CONTAINS(rig.faultMessage(), "outside the 32 KiB flash");
    }
    {
        // Jump to a target beyond flash faults at the jump.
        Rig rig;
        rig.load({encJmpWord0(0x4000), 0x4000});
        EXPECT_EQ(rig.cpu.run(10), 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0u);
        EXPECT_CONTAINS(rig.faultMessage(), "Jump target 0x8000");
        EXPECT_CONTAINS(rig.faultMessage(), "outside the 32 KiB flash");
    }
    {
        // CALL to a target beyond flash faults before touching the stack.
        Rig rig;
        rig.load({encCallWord0(0x4000), 0x4000});
        EXPECT_EQ(rig.cpu.run(10), 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_EQ(rig.pc(), 0u);
        EXPECT_CONTAINS(rig.faultMessage(), "Call target 0x8000");
    }
    {
        // Relative branch to a negative word address faults cleanly.
        Rig rig;
        rig.load({encRjmp(-2), encNop()});
        EXPECT_EQ(rig.cpu.run(10), 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0u);
        EXPECT_CONTAINS(rig.faultMessage(), "Branch target");
        EXPECT_CONTAINS(rig.faultMessage(), "outside");
    }
    {
        // Relative branch near the end that would leave flash.
        Rig rig;
        rig.bus.loadProgram({encJmpWord0(0x3FFF), 0x3FFFu});
        rig.bus.putFlashByte(0x3FFF * 2, static_cast<uint8_t>(encRjmp(1) & 0xFF));
        rig.bus.putFlashByte(0x3FFF * 2 + 1, static_cast<uint8_t>(encRjmp(1) >> 8));
        rig.cpu.reset(rig.bus);
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 3u); // JMP only; the RJMP faults
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0x3FFF * 2);
        EXPECT_CONTAINS(rig.faultMessage(), "Branch target");
    }
    {
        // Jump into memory the bus reports as non-executable.
        Rig rig;
        rig.bus.exec_limit = 16; // bytes
        rig.load({encJmpWord0(0x0010), 0x0010}); // target byte 0x20
        const uint64_t used = rig.cpu.run(10);
        EXPECT_EQ(used, 3u); // JMP executes; the next fetch fails
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0x20u);
        EXPECT_CONTAINS(rig.faultMessage(), "No executable program memory at PC 0x0020");
    }
    {
        // A 32-bit instruction whose second word is not executable.
        Rig rig;
        rig.bus.exec_limit = 2;
        rig.load({encLds(16), 0x0100});
        const uint64_t used = rig.cpu.run(10);
        EXPECT_EQ(used, 0u);
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 0u);
        EXPECT_CONTAINS(rig.faultMessage(), "No executable program memory at PC 0x0002");
    }
    {
        // RET with an invalid return address faults; the return address has
        // already been popped from the stack.
        Program p;
        p.add(encLdi(16, 0x00));
        p.add(encPush(16));
        p.add(encLdi(16, 0x40));
        p.add(encPush(16));
        p.add(encRet()); // return word = 0x4000
        p.add(encRjmp(-1));
        Rig rig;
        rig.load(p);
        const uint64_t used = rig.cpu.run(100);
        EXPECT_EQ(used, 6u); // LDI(1)+PUSH(2)+LDI(1)+PUSH(2)
        EXPECT_TRUE(rig.cpu.faulted());
        EXPECT_EQ(rig.pc(), 4u * 2u);
        EXPECT_EQ(rig.sp(), 0x08FFu);
        EXPECT_CONTAINS(rig.faultMessage(), "Return target 0x8000");
    }
    {
        // Data accesses outside SRAM are forwarded to the bus without faulting.
        Rig rig;
        Program p;
        p.add(encLdi(16, 0xAB));
        p.sts(16, 0x0900);
        p.lds(17, 0x0900);
        p.lds(18, 0xABCD);
        const uint32_t done = p.here();
        p.add(encRjmp(-1));
        rig.load(p);
        runToPc(rig, done * 2u);
        EXPECT_TRUE(!rig.cpu.faulted());
        EXPECT_EQ(rig.reg(17), 0xABu);
        EXPECT_EQ(rig.bus.data[0x0900], 0xABu);
        EXPECT_EQ(rig.reg(18), 0u); // unmapped reads return 0 from the mock bus
    }
}

void testHandAssembledProgram()
{
    // Sum 1..10 in a loop, store the result in SRAM, double it in a subroutine,
    // store the doubled value, then spin. Exercises LDI, ADD, DEC, BRNE,
    // STS, MOV, RCALL, RET, and a second STS.
    Program p;
    p.add(encLdi(16, 0)); // sum
    p.add(encLdi(17, 10)); // i
    const uint32_t loop = p.here(); // word 2
    p.add(encAdd(16, 17));
    p.add(encDec(17));
    p.brneTo(loop);
    p.sts(16, 0x0100);     // words 5,6: RAM[0x0100] = sum
    p.add(encMov(24, 16));
    p.rcallTo(12);         // word 8: call double at word 12
    p.sts(24, 0x0101);     // words 9,10
    const uint32_t spin = p.here(); // word 11
    p.add(encRjmp(-1));
    EXPECT_EQ(p.here(), 12u);
    p.add(encAdd(24, 24)); // double
    p.add(encRet());

    Rig rig;
    rig.load(p);
    runToPc(rig, spin * 2u);
    EXPECT_TRUE(!rig.cpu.faulted());
    EXPECT_TRUE(!rig.cpu.halted());
    EXPECT_EQ(rig.reg(16), 55u);
    EXPECT_EQ(rig.reg(17), 0u);
    EXPECT_EQ(rig.reg(24), 110u);
    EXPECT_EQ(rig.bus.data[0x0100], 55u);
    EXPECT_EQ(rig.bus.data[0x0101], 110u);
    EXPECT_EQ(rig.sp(), 0x08FFu);
    EXPECT_EQ(rig.sreg(), 0u);
    EXPECT_EQ(rig.cpu.cycles(), 54u);
    EXPECT_EQ(rig.pc(), spin * 2u);
    // One more iteration of the spin loop costs 2 cycles and stays put.
    EXPECT_EQ(rig.cpu.run(1), 2u);
    EXPECT_EQ(rig.cpu.cycles(), 56u);
    EXPECT_EQ(rig.pc(), spin * 2u);

    // Replay after reset produces the same cycles and state.
    rig.reset();
    runToPc(rig, spin * 2u);
    EXPECT_EQ(rig.cpu.cycles(), 54u);
    EXPECT_EQ(rig.reg(16), 55u);
    EXPECT_EQ(rig.bus.data[0x0101], 110u);
}

struct TestEntry {
    const char* name;
    void (*fn)();
};

} // namespace

int main()
{
    const TestEntry tests[] = {
        {"reset_and_debug_state", testResetAndDebugState},
        {"data_space_mapping", testDataSpaceMapping},
        {"in_out_sbi_cbi_sreg", testInOutSbiCbiAndSreg},
        {"alu_flags", testAluFlags},
        {"multiply_and_mov", testMultiplyAndMov},
        {"branches", testBranches},
        {"stack_and_calls", testStackAndCalls},
        {"load_store", testLoadStore},
        {"lds_sts", testLdsSts},
        {"lpm_elpm", testLpmElpm},
        {"skip_instructions", testSkipInstructions},
        {"cycle_accounting", testCycleAccounting},
        {"halting", testHalting},
        {"fault_handling", testFaultHandling},
        {"hand_assembled_program", testHandAssembledProgram},
    };

    std::printf("ATmega328P core tests\n");
    std::printf("---------------------\n");
    for (const TestEntry& test : tests) {
        g_currentTest = test.name;
        const int before = g_failures;
        test.fn();
        const bool ok = (g_failures == before);
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", test.name);
    }
    std::printf("---------------------\n");
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
