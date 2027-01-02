// smw_cpu.c against snesrecomp's interp816: every opcode, in every width, from random registers and memory. The same
// registers, flags, memory and cycles after each.
//
//   cpu_test [ROUNDS an opcode and width] [SEED]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smw_cpu.h"
#include "snes/interp816.h"

void Die(const char *error) { fprintf(stderr, "cpu_test: %s\n", error); exit(1); }

enum { kMemory = 1 << 24, kWrites = 16 };
static uint8_t *memory;  // all the CPU can address, for both
static struct { uint32_t at; uint8_t before, after; } writes[kWrites];
static int write_count;

static uint8_t read_byte(void *m, uint32_t at) { (void)m; return memory[at & 0xffffff]; }
static void write_byte(void *m, uint32_t at, uint8_t value) {
  (void)m;
  at &= 0xffffff;
  if (write_count == kWrites) Die("more writes than an instruction makes");
  writes[write_count].at = at, writes[write_count++].before = memory[at];
  memory[at] = value;
}

static uint32_t state = 1;
static uint32_t rnd(void) { state ^= state << 13, state ^= state >> 17, state ^= state << 5; return state; }
// Often an edge: wraps and carries are where mistakes are
static uint16_t rnd16(void) {
  static const uint16_t edges[] = { 0, 1, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0xfffe, 0xffff, 0x1fff, 0x99, 0x9999 };
  const uint32_t r = rnd();
  return r & 7 ? (uint16_t)(r >> 16) : edges[(r >> 8) % 13];
}

static uint64_t hash_memory(void) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (uint32_t i = 0; i < kMemory; i += 8) { uint64_t w; memcpy(&w, memory + i, 8); h = (h ^ w) * 0x100000001b3ull; }
  return h;
}

int main(int argc, char **argv) {
  const int rounds = argc > 1 ? atoi(argv[1]) : 2000;
  if (argc > 2) state = (uint32_t)strtoul(argv[2], NULL, 0) | 1;
  memory = malloc(kMemory);
  for (uint32_t i = 0; i < kMemory; i += 4) { const uint32_t r = rnd(); memcpy(memory + i, &r, 4); }
  for (uint32_t i = 0; i < 2048; i++) smw_cpu_read_pages[i] = smw_cpu_write_pages[i] = memory + (i << 13);
  const uint64_t filled = hash_memory();
  Interp816 *in = interp816_init(NULL, read_byte, write_byte);
  interp816_set_brk_hook_enabled(in, false);
  static CpuState cpu;
  long ran = 0, wrong = 0;
  for (int opcode = 0; opcode < 256; opcode++) {
    if (opcode == 0xcb || opcode == 0xdb) continue;  // WAI and STP: the game has neither
    int bad = 0;
    for (int i = 0; i < rounds * 4; i++) {
      memset(&cpu, 0, sizeof cpu);
      cpu.P = (uint8_t)((rnd() >> 8 & 0xcf) | (i & 3) << 4);
      if (rnd() >> 16 & 3) cpu.P &= ~8;
      cpu.A = rnd16(), cpu.X = rnd16(), cpu.Y = rnd16(), cpu.S = rnd16(), cpu.D = rnd() & 0x100 ? rnd16() & 0xff00 : rnd16();
      cpu.DB = (uint8_t)(rnd() >> 9);
      cpu_p_to_mirrors(&cpu);
      uint32_t pc24 = rnd() >> 8;
      if (rnd() >> 8 & 1) pc24 = (pc24 & 0xffe000) | 0x1ffb | (rnd() >> 8 & 7);  // across pages and banks
      pc24 &= 0xffffff;
      // And the stack on the instruction itself: what it pushes may be what it has yet to fetch
      if ((rnd() >> 8 & 15) == 0) pc24 &= 0xffff, cpu.S = (uint16_t)(pc24 + (rnd() >> 8 & 7));
      in->a = cpu.A, in->x = cpu.X, in->y = cpu.Y, in->sp = cpu.S, in->dp = cpu.D, in->db = cpu.DB;
      in->pc = (uint16_t)pc24, in->k = (uint8_t)(pc24 >> 16), in->e = false;
      interp816_setFlags(in, cpu.P);
      const CpuState start = cpu;
      const uint8_t held = memory[pc24];
      memory[pc24] = (uint8_t)opcode;
      // The reference clears Y on PEA $C2AE, which it does not explain; neither the processor nor recompiled code does
      if (opcode == 0xf4 && memory[(pc24 & 0xff0000) | ((pc24 + 1) & 0xffff)] == 0xae &&
          memory[(pc24 & 0xff0000) | ((pc24 + 2) & 0xffff)] == 0xc2) { memory[pc24] = held; continue; }
      write_count = 0;
      const unsigned want_cycles = (unsigned)interp816_runOpcode(in);
      for (int w = 0; w < write_count; w++) writes[w].after = memory[writes[w].at];
      for (int w = write_count - 1; w >= 0; w--) memory[writes[w].at] = writes[w].before;
      uint32_t pc = pc24;
      const unsigned cycles = smw_cpu_step(&cpu, &pc);
      bool same = cycles == want_cycles && pc == ((uint32_t)in->k << 16 | in->pc) && cpu.A == in->a && cpu.X == in->x &&
          cpu.Y == in->y && cpu.S == in->sp && cpu.D == in->dp && cpu.DB == in->db && cpu.P == interp816_getFlags(in);
      for (int w = 0; w < write_count; w++) same &= memory[writes[w].at] == writes[w].after;
      for (int w = write_count - 1; w >= 0; w--) memory[writes[w].at] = writes[w].before;
      ran++;
      if (!same && ++wrong && bad++ < 2)
        printf("%02X at %06X, P %02X A %04X X %04X Y %04X S %04X D %04X DB %02X:\n"
               "  want %u cycles, %02X%04X P %02X A %04X X %04X Y %04X S %04X D %04X DB %02X\n"
               "  got  %u cycles, %06X P %02X A %04X X %04X Y %04X S %04X D %04X DB %02X\n", opcode, pc24, start.P, start.A,
               start.X, start.Y, start.S, start.D, start.DB, want_cycles, in->k, in->pc, interp816_getFlags(in), in->a,
               in->x, in->y, in->sp, in->dp, in->db, cycles, pc, cpu.P, cpu.A, cpu.X, cpu.Y, cpu.S, cpu.D, cpu.DB);
      memory[pc24] = held;
    }
  }
  // Every write the reference made was undone, so one only smw_cpu.c makes is still there
  if (hash_memory() != filled) wrong++, printf("memory was written that should not have been\n");
  printf("%ld instructions, %ld wrong\n", ran, wrong);
  return wrong != 0;
}
