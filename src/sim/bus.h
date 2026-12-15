// SPDX-License-Identifier: MIT
#pragma once

#include <QtGlobal>

#include <cstdint>

namespace swmcu::sim {

// Abstract memory and peripheral bus shared by all CPU cores.
//
// Addresses are byte addresses in the CPU's own address space. All targets are
// little-endian. Implementations must tolerate unaligned read16/read32 calls by
// composing bytes, and must return 0 for unmapped reads (optionally recording a
// bus fault through the concrete machine layer).
//
// The `cycles` argument carries the CPU's monotonic cycle counter since reset.
// Peripherals that depend on time (SysTick, timers, PWM capture) use it to
// compute elapsed time lazily, without requiring a tick callback per cycle.
class Bus {
public:
    virtual ~Bus() = default;

    // Address from which the CPU core fetches its initial vector table / reset
    // target. ARM cores read SP and PC from bootAddress and bootAddress + 4;
    // RISC-V cores start executing at bootAddress; AVR cores start at word 0
    // and use readProgram16() below.
    virtual uint32_t bootAddress() const = 0;

    virtual uint8_t read8(uint32_t addr, uint64_t cycles) = 0;
    virtual uint16_t read16(uint32_t addr, uint64_t cycles) = 0;
    virtual uint32_t read32(uint32_t addr, uint64_t cycles) = 0;
    virtual void write8(uint32_t addr, uint8_t value, uint64_t cycles) = 0;
    virtual void write16(uint32_t addr, uint16_t value, uint64_t cycles) = 0;
    virtual void write32(uint32_t addr, uint32_t value, uint64_t cycles) = 0;

    // Program-memory reads. On AVR, code lives in a separate flash address
    // space that is not mapped into the data bus, so the core fetches
    // instructions through these two methods. ARM and RISC-V cores normally
    // fetch with read8/read32, but their machines implement these too.
    virtual uint16_t readProgram16(uint32_t byteAddress) = 0;
    virtual uint8_t readProgram8(uint32_t byteAddress) = 0;

    // True when byteAddress can legally hold an instruction on this machine.
    // Cores should check this at reset and at every instruction fetch and fault
    // cleanly instead of executing zeros from unmapped memory. The default
    // implementation keeps simple test buses working; real machines override it.
    virtual bool isExecutable(uint32_t byteAddress) const
    {
        Q_UNUSED(byteAddress);
        return true;
    }
};

} // namespace swmcu::sim
