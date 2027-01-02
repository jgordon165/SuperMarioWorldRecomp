#include "smw_cpu.h"

#include <string.h>

#include "common_rtl.h"
#include "snes/cart.h"
#include "snes/snes.h"

#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

extern Snes *g_snes;
extern uint8_t g_memsel;  // $420D: the upper banks at 6 clocks a cycle, not 8

const uint8_t *smw_cpu_read_pages[2048];
uint8_t *smw_cpu_write_pages[2048];
#define READ_PAGE(a) smw_cpu_read_pages[(a) >> 13]
#define WRITE_PAGE(a) smw_cpu_write_pages[(a) >> 13]

enum { kNever = 0xffffffffu, kSlice = 1 << 16 };
static const uint64_t kTooLong = 400000000;  // cycles in one call, two minutes of the SNES's: it is lost

// The CPU between the four interpreters, one for each width of A and of X and Y.
typedef struct {
  CpuState *cpu;
  uint32_t a, x, y, s, d, pc, pb, db;     // pb and db are banks << 16
  uint32_t n, z;                          // N is n's bit 15; Z is z == 0
  uint32_t c, v;                          // 0 or 1
  uint8_t i, dec, e, m8, x8;
  uint32_t cycles, limit;                 // not yet given to cpu; where to stop
  uint32_t stop_pc, stop_flag, stop_value, entry_s;
  bool calls, done;
  uint64_t began;
} Fast;

static uint64_t total_cycles;
uint64_t smw_cpu_cycles(void) { return total_cycles; }

static void give_time(Fast *f, uint32_t cycles) {
  CpuState *cpu = f->cpu;
  cpu->coprocessor_master_cycles = cpu->master_cycles;
  cpu->cycles += cycles;
  cpu->master_cycles += cycles * (g_memsel && (f->pb & 0x800000) ? 6 : 8);
  total_cycles += cycles;
  if (UNLIKELY(total_cycles - f->began > kTooLong)) Die("the game stopped responding");
}

static __attribute__((noinline)) uint32_t slow_read8(Fast *f, uint32_t at, uint32_t bus, uint32_t cycles) {
  give_time(f, cycles);
  f->cpu->open_bus = (uint8_t)bus;
  return cpu_read8(f->cpu, (uint8_t)(at >> 16), (uint16_t)at);
}
static __attribute__((noinline)) void slow_write8(Fast *f, uint32_t at, uint32_t value, uint32_t cycles) {
  give_time(f, cycles);
  cpu_write8(f->cpu, (uint8_t)(at >> 16), (uint16_t)at, (uint8_t)value);
}
static uint32_t any_read8(Fast *f, uint32_t at, uint32_t bus) {
  const uint8_t *page = READ_PAGE(at);
  return page ? page[at & 0x1fff] : slow_read8(f, at, bus, 0);
}
static void any_write8(Fast *f, uint32_t at, uint32_t value) {
  uint8_t *page = WRITE_PAGE(at);
  if (page) page[at & 0x1fff] = (uint8_t)value;
  else slow_write8(f, at, value, 0);
}
// A word across two pages, or not in memory: whole where the engine takes words (the sound ports are read so)
static __attribute__((noinline)) uint32_t slow_read16(Fast *f, uint32_t lo, uint32_t hi, uint32_t bus, uint32_t cycles) {
  give_time(f, cycles);
  if (!READ_PAGE(lo) && hi == lo + 1 && (lo & 0xffff) != 0xffff) {
    f->cpu->open_bus = (uint8_t)bus;
    return cpu_read16(f->cpu, (uint8_t)(lo >> 16), (uint16_t)lo);
  }
  const uint32_t low = any_read8(f, lo, bus);
  return low | any_read8(f, hi, low) << 8;
}
static __attribute__((noinline)) void slow_write16(Fast *f, uint32_t lo, uint32_t hi, uint32_t value, uint32_t cycles, bool high_first) {
  give_time(f, cycles);
  if (high_first) any_write8(f, hi, value >> 8), any_write8(f, lo, value);
  else if (!WRITE_PAGE(lo) && hi == lo + 1 && (lo & 0xffff) != 0xffff)
    cpu_write16(f->cpu, (uint8_t)(lo >> 16), (uint16_t)lo, (uint16_t)value);
  else any_write8(f, lo, value), any_write8(f, hi, value >> 8);
}
// The instruction where its bytes do not lie together: a page's end
static __attribute__((noinline)) const uint8_t *slow_fetch(Fast *f, uint32_t pc, uint8_t bytes[4]) {
  for (uint32_t i = 0; i < 4; i++) {
    const uint32_t at = f->pb | ((pc + i) & 0xffff);
    const uint8_t *page = READ_PAGE(at);
    // Past the instruction this may be a register, which reading would change; code is never there
    bytes[i] = page ? page[at & 0x1fff] : ((at & 0x7fff) >= 0x2000 && (at & 0xffff) < 0x6000 && !(at & 0x400000)) ? 0
        : cpu_read8(f->cpu, (uint8_t)(at >> 16), (uint16_t)at);
  }
  return bytes;
}

// Decimal arithmetic, four bits at a time, as snes/interp816.c has it. In and out: A, the carry; V goes to *v.
static uint32_t decimal_add(uint32_t a, uint32_t value, uint32_t *c, uint32_t *v, bool byte) {
  int r = (int)((a & 0xf) + (value & 0xf) + *c);
  if (r > 0x9) r = ((r + 0x6) & 0xf) + 0x10;
  r = (int)(a & 0xf0) + (int)(value & 0xf0) + r;
  const uint32_t top = byte ? 0x80 : 0x8000;
  if (!byte) {
    if (r > 0x9f) r = ((r + 0x60) & 0xff) + 0x100;
    r = (int)(a & 0xf00) + (int)(value & 0xf00) + r;
    if (r > 0x9ff) r = ((r + 0x600) & 0xfff) + 0x1000;
    r = (int)(a & 0xf000) + (int)(value & 0xf000) + r;
  }
  *v = (a & top) == (value & top) && (value & top) != ((uint32_t)r & top);
  if (r > (byte ? 0x9f : 0x9fff)) r += byte ? 0x60 : 0x6000;
  *c = r > (byte ? 0xff : 0xffff);
  return (uint32_t)r & (byte ? 0xff : 0xffff);
}
static uint32_t decimal_subtract(uint32_t a, uint32_t value, uint32_t *c, uint32_t *v, bool byte) {
  value ^= byte ? 0xff : 0xffff;
  int r = (int)((a & 0xf) + (value & 0xf) + *c);
  if (r < 0x10) r = (r - 0x6) & (r - 0x6 < 0 ? 0xf : 0x1f);
  r = (int)(a & 0xf0) + (int)(value & 0xf0) + r;
  const uint32_t top = byte ? 0x80 : 0x8000;
  if (!byte) {
    if (r < 0x100) r = (r - 0x60) & (r - 0x60 < 0 ? 0xff : 0x1ff);
    r = (int)(a & 0xf00) + (int)(value & 0xf00) + r;
    if (r < 0x1000) r = (r - 0x600) & (r - 0x600 < 0 ? 0xfff : 0x1fff);
    r = (int)(a & 0xf000) + (int)(value & 0xf000) + r;
  }
  *v = (a & top) == (value & top) && (value & top) != ((uint32_t)r & top);
  if (r < (byte ? 0x100 : 0x10000)) r -= byte ? 0x60 : 0x6000;
  *c = r > (byte ? 0xff : 0xffff);
  return (uint32_t)r & (byte ? 0xff : 0xffff);
}

static uint32_t flags_of(const Fast *f) {
  return (f->n >> 15 & 1) << 7 | f->v << 6 | (uint32_t)f->m8 << 5 | (uint32_t)f->x8 << 4 | (uint32_t)f->dec << 3 |
      (uint32_t)f->i << 2 | (uint32_t)(f->z == 0) << 1 | f->c;
}
static void set_flags(Fast *f, uint32_t p) {
  f->n = (p & 0x80) << 8, f->v = p >> 6 & 1, f->m8 = p >> 5 & 1, f->x8 = p >> 4 & 1;
  f->dec = p >> 3 & 1, f->i = p >> 2 & 1, f->z = ~p & 2, f->c = p & 1;
  if (f->e) f->m8 = f->x8 = 1, f->s = 0x100 | (f->s & 0xff);
  if (f->x8) f->x &= 0xff, f->y &= 0xff;
}

// Cycles with 8-bit registers, no page crossed and the direct page aligned (snes/interp816.c, cyclesPerOpcode)
static const uint8_t kCycles[256] = {
  7, 6, 7, 4, 5, 3, 5, 6, 3, 2, 2, 4, 6, 4, 6, 5,  2, 5, 5, 7, 5, 4, 6, 6, 2, 4, 2, 2, 6, 4, 7, 5,
  6, 6, 8, 4, 3, 3, 5, 6, 4, 2, 2, 5, 4, 4, 6, 5,  2, 5, 5, 7, 4, 4, 6, 6, 2, 4, 2, 2, 4, 4, 7, 5,
  6, 6, 2, 4, 7, 3, 5, 6, 3, 2, 2, 3, 3, 4, 6, 5,  2, 5, 5, 7, 7, 4, 6, 6, 2, 4, 3, 2, 4, 4, 7, 5,
  6, 6, 6, 4, 3, 3, 5, 6, 4, 2, 2, 6, 5, 4, 6, 5,  2, 5, 5, 7, 4, 4, 6, 6, 2, 4, 4, 2, 6, 4, 7, 5,
  3, 6, 4, 4, 3, 3, 3, 6, 2, 2, 2, 3, 4, 4, 4, 5,  2, 6, 5, 7, 4, 4, 4, 6, 2, 5, 2, 2, 4, 5, 5, 5,
  2, 6, 2, 4, 3, 3, 3, 6, 2, 2, 2, 4, 4, 4, 4, 5,  2, 5, 5, 7, 4, 4, 4, 6, 2, 4, 2, 2, 4, 4, 4, 5,
  2, 6, 3, 4, 3, 3, 5, 6, 2, 2, 2, 3, 4, 4, 6, 5,  2, 5, 5, 7, 6, 4, 6, 6, 2, 4, 3, 3, 6, 4, 7, 5,
  2, 6, 3, 4, 3, 3, 5, 6, 2, 2, 2, 3, 4, 4, 6, 5,  2, 5, 5, 7, 5, 4, 6, 6, 2, 4, 4, 2, 8, 4, 7, 5,
};

#define M8 1
#define X8 1
#define RUN run_m1x1
#include "smw_cpu_ops.h"
#define M8 1
#define X8 0
#define RUN run_m1x0
#include "smw_cpu_ops.h"
#define M8 0
#define X8 1
#define RUN run_m0x1
#include "smw_cpu_ops.h"
#define M8 0
#define X8 0
#define RUN run_m0x0
#include "smw_cpu_ops.h"

static void dispatch(Fast *f) {
  static void (*const runs[2][2])(Fast *) = { { run_m0x0, run_m0x1 }, { run_m1x0, run_m1x1 } };
  runs[f->m8][f->x8](f);
}

static void load(Fast *f, CpuState *cpu, uint32_t pc24) {
  memset(f, 0, sizeof *f);
  f->cpu = cpu;
  f->a = cpu->A, f->x = cpu->X, f->y = cpu->Y, f->s = cpu->S, f->d = cpu->D;
  f->pc = pc24 & 0xffff, f->pb = pc24 & 0xff0000, f->db = (uint32_t)cpu->DB << 16;
  f->e = cpu->emulation;
  cpu_mirrors_to_p(cpu);
  f->n = cpu->_flag_N ? 0x8000 : 0, f->z = !cpu->_flag_Z, f->c = cpu->_flag_C != 0, f->v = cpu->_flag_V != 0;
  f->i = cpu->_flag_I != 0, f->dec = cpu->_flag_D != 0, f->m8 = cpu->m_flag != 0, f->x8 = cpu->x_flag != 0;
  f->stop_pc = kNever, f->entry_s = cpu->S, f->began = total_cycles;
}

static void store(const Fast *f) {
  CpuState *cpu = f->cpu;
  cpu->A = (uint16_t)f->a, cpu->X = (uint16_t)f->x, cpu->Y = (uint16_t)f->y;
  cpu->S = (uint16_t)f->s, cpu->D = (uint16_t)f->d, cpu->DB = (uint8_t)(f->db >> 16), cpu->PB = (uint8_t)(f->pb >> 16);
  cpu->emulation = f->e;
  cpu->P = (uint8_t)flags_of(f);
  cpu_p_to_mirrors(cpu);
}

static void map_memory(void) {
  static const Cart *mapped;
  const Cart *cart = g_snes->cart;
  if (mapped == cart) return;
  mapped = cart;
  memset(smw_cpu_read_pages, 0, sizeof smw_cpu_read_pages);
  memset(smw_cpu_write_pages, 0, sizeof smw_cpu_write_pages);
  for (uint32_t i = 0; i < 2048; i++) {
    const uint32_t bank = i >> 3, page = i & 7;
    if (bank == 0x7e || bank == 0x7f)
      smw_cpu_read_pages[i] = smw_cpu_write_pages[i] = g_ram + ((bank & 1) << 16 | page << 13);
    else if (!(bank & 0x40) && page == 0) smw_cpu_read_pages[i] = smw_cpu_write_pages[i] = g_ram;
    else if (page >= 4) smw_cpu_read_pages[i] = cart_getRomPtr((Cart *)cart, (uint8_t)bank, (uint16_t)(page << 13));
  }
}

static void run(Fast *f) {
  map_memory();
  f->limit = kSlice;
  while (!f->done) {
    dispatch(f);
    if (f->cycles >= kSlice) give_time(f, f->cycles), f->cycles = 0;
  }
  give_time(f, f->cycles);
  store(f);
}

void smw_cpu_call(CpuState *cpu, uint32_t entry) {
  Fast f;
  load(&f, cpu, entry);
  f.calls = true;
  run(&f);
}

void smw_cpu_run_to(CpuState *cpu, uint32_t entry, uint32_t stop, uint16_t flag, uint8_t value) {
  Fast f;
  load(&f, cpu, entry);
  f.stop_pc = stop, f.stop_flag = flag, f.stop_value = value;
  run(&f);
}

unsigned smw_cpu_step(CpuState *cpu, uint32_t *pc24) {
  Fast f;
  load(&f, cpu, *pc24);
  f.limit = 1;
  dispatch(&f);
  store(&f);
  *pc24 = f.pb | f.pc;
  return f.cycles;
}
