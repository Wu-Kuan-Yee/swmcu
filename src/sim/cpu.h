// SPDX-License-Identifier: MIT
#pragma once

#include "bus.h"

#include <QString>
#include <QVariantMap>
#include <cstdint>

namespace swmcu::sim {

// Common interface implemented by every simulated CPU core.
//
// Contract for run(maxCycles):
//   * Execute instructions until at least maxCycles cycles have been consumed,
//     or until the core halts or faults. A single instruction may overshoot the
//     budget by a few cycles.
//   * Return the number of cycles actually executed in this call. The core's
//     cycles() counter increases by the same amount.
//   * If the core is already halted or faulted, return 0 immediately.
//   * Faults must never throw or abort: record a human-readable message in
//     faultMessage(), set faulted() to true and return the cycles executed so
//     far. The engine displays the message and stops.
//   * Halted state is used for WFI/SLEEP. reset() clears both flags.
//
// Cycle accounting is intentionally approximate (one cycle per simple
// instruction, extra cycles for long branches, 32-bit Thumb-2 instructions,
// loads/stores and taken branches). It must be deterministic so that tests and
// firmware timing remain reproducible.
class CpuCore {
public:
    virtual ~CpuCore() = default;

    // "arm", "avr" or "riscv".
    virtual QString architecture() const = 0;
    // Human-readable core name, e.g. "Cortex-M3 (Thumb-2)".
    virtual QString coreName() const = 0;

    // Reset all architectural state and begin fetching from the bus's boot
    // address (see Bus::bootAddress()). The bus pointer remains owned by the
    // caller and must outlive the core.
    virtual void reset(Bus& bus) = 0;

    // Run for up to roughly maxCycles cycles. See the contract above.
    virtual uint64_t run(uint64_t maxCycles) = 0;

    // Current instruction address in bytes (for AVR this is wordPC * 2).
    virtual uint32_t pc() const = 0;

    // Total cycles executed since the last reset().
    virtual uint64_t cycles() const = 0;

    virtual bool halted() const = 0;
    virtual bool faulted() const = 0;
    virtual QString faultMessage() const = 0;

    // Register snapshot for the inspector. Keys are architecture specific:
    //   ARM:     r0..r12, sp, lr, pc, xpsr, cycles
    //   AVR:     r0..r31, sp, sreg, pc, cycles
    //   RISC-V:  x0..x31, pc, cycles
    // Values may be uint32_t or QString; pc is always a byte address.
    virtual QVariantMap debugState() const = 0;
};

} // namespace swmcu::sim
