// A game with no recompiled program, for a build made without a ROM: empty tables in place of the recompiler's, and
// the entry points the game's code calls (src/smw_rtl.c, src/smw_00.c) run by smw_cpu.c on the player's ROM. It holds no
// game code.
//
// SMW_ENGINE_INTERPRETER=1 in the environment (the tests only) has snesrecomp's own interpreter run them, to compare.
#include <stdlib.h>

#include "cpu_state.h"
#include "funcs.h"
#include "smw_cpu.h"
#include "snes/interp_bridge.h"

const DispatchEntry g_dispatch_table[] = { { 0xFFFFFFFFu, { 0, 0, 0, 0 }, 0 } };
const unsigned g_dispatch_table_count = 0;
const RamRoutineGuard g_ram_routine_guards[] = { { 0xFFFFFFFFu, 0, 0 } };
const unsigned g_ram_routine_guard_count = 0;
const AotResumeEntry g_aot_resume_table[] = { { 0xFFFFFFFFu, 0, 0 } };
const unsigned g_aot_resume_count = 0;

enum { kMainLoop = 0x00806B, kWaitingForVblank = 0x10 };

static bool engines_own(void) {
#ifdef __XSDK__
  return false;
#else
  static int own = -1;
  if (own < 0) own = getenv("SMW_ENGINE_INTERPRETER") != NULL;
  return own;
#endif
}

// The reset routine ends at the main loop, its flag set, as the recompiled one does (recomp/bank00.cfg, I_RESET).
void I_RESET(CpuState *cpu) {
  if (engines_own()) interp_bridge_run_loop(cpu, 0x008000, kMainLoop, kWaitingForVblank, 1);
  else smw_cpu_run_to(cpu, 0x008000, kMainLoop, kWaitingForVblank, 1);
}
static void interrupt(CpuState *cpu, uint32_t entry) {
  if (engines_own()) interp_bridge_run_interrupt(cpu, entry);
  else smw_cpu_call(cpu, entry);
}
void I_NMI(CpuState *cpu) { interrupt(cpu, 0x00816A); }
void I_IRQ(CpuState *cpu) { interrupt(cpu, 0x008374); }

// Routines whose caller has pushed the return frame. All but the first are only reached by the Falcon and co-op mods.
#define INTERPRETED(name, pc) \
  void name(CpuState *cpu) { if (engines_own()) interp_bridge_run(cpu, pc); else smw_cpu_call(cpu, pc); }
INTERPRETED(InitAndMainLoop_ProcessGameMode, 0x009322)
INTERPRETED(GenerateTile, 0x00BEB0)
INTERPRETED(GetPlayerLevelCollisionMap16ID_Entry2, 0x00F465)
INTERPRETED(SprStatus02_Dead_SetNorSprStatus04, 0x019ACB)
INTERPRETED(CheckPlayerToNormalSpriteColl_01AB46, 0x01AB46)
INTERPRETED(SpawnBrickPieces, 0x028663)
INTERPRETED(KillNormalSprite_AcceptedConsequence, 0x02C7B1)
INTERPRETED(SpawnSpinJumpStars, 0x07FC3B)
