// A quick 65816 for a build without a recompiled program: it runs the player's ROM in place of snesrecomp's interpreter,
// which models every bus cycle and takes some twenty times the work. Time passes as in recompiled code: an instruction's
// cycles are added up before what it does to the hardware is done. ROM and work RAM are read and written directly; the
// registers and battery RAM go through the engine's cpu_read8 and cpu_write8, as recompiled code's do.
//
// Results are snesrecomp's interp816's, opcode by opcode: tests/cpu_test.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cpu_state.h"

// Runs the routine at entry until the return that takes the stack past where it is now: the caller has pushed a JSR's,
// JSL's or interrupt's frame.
void smw_cpu_call(CpuState *cpu, uint32_t entry);
// Runs from entry until it reaches stop with work RAM's byte at flag holding value.
void smw_cpu_run_to(CpuState *cpu, uint32_t entry, uint32_t stop, uint16_t flag, uint8_t value);

// For the tests: memory in 8 KB pages, NULL where the engine is asked; and one instruction at *pc24.
extern const uint8_t *smw_cpu_read_pages[2048];
extern uint8_t *smw_cpu_write_pages[2048];
unsigned smw_cpu_step(CpuState *cpu, uint32_t *pc24);
// Cycles run since the start.
uint64_t smw_cpu_cycles(void);
