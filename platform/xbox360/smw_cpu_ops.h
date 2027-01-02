// One of smw_cpu.c's four interpreters: M8 and X8 say whether A, and X and Y, are 8 bits wide; RUN is its name. It runs
// until the widths change, the routine ends, or f->limit cycles have gone by.
//
// An instruction's cycles are added up before it touches memory, so a register sees the right time. `bus` is the last
// byte fetched, which a register's undriven bits read as. Addresses are 24 bits; lo and hi are an operand's two bytes.

#ifndef SMW_CPU_OPS
#define SMW_CPU_OPS
#define WORD(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8)
#define READ8(to, at) do { \
    const uint32_t a_ = (at); const uint8_t *const p_ = READ_PAGE(a_); \
    if (LIKELY(p_)) to = p_[a_ & 0x1fff]; \
    else to = slow_read8(f, a_, bus, cycles), cycles = 0; } while (0)
#define WRITE8(at, value) do { \
    const uint32_t a_ = (at), v_ = (value); uint8_t *const p_ = WRITE_PAGE(a_); \
    if (LIKELY(p_)) p_[a_ & 0x1fff] = (uint8_t)v_; \
    else slow_write8(f, a_, v_, cycles), cycles = 0; } while (0)
#define READ16(to, at, next) do { \
    const uint32_t a_ = (at); const uint8_t *const p_ = READ_PAGE(a_); \
    if (LIKELY(p_ && (a_ & 0x1fff) != 0x1fff)) to = WORD(&p_[a_ & 0x1fff]); \
    else if (p_ && READ_PAGE(next)) to = p_[a_ & 0x1fff] | (uint32_t)READ_PAGE(next)[(next) & 0x1fff] << 8; \
    else to = slow_read16(f, a_, (next), bus, cycles), cycles = 0; } while (0)
#define WRITE16(at, next, value, high_first) do { \
    const uint32_t a_ = (at), v_ = (value); uint8_t *const p_ = WRITE_PAGE(a_); \
    if (LIKELY(p_ && (a_ & 0x1fff) != 0x1fff)) p_[a_ & 0x1fff] = (uint8_t)v_, p_[(a_ & 0x1fff) + 1] = (uint8_t)(v_ >> 8); \
    else if (p_ && WRITE_PAGE(next)) p_[a_ & 0x1fff] = (uint8_t)v_, WRITE_PAGE(next)[(next) & 0x1fff] = (uint8_t)(v_ >> 8); \
    else slow_write16(f, a_, (next), v_, cycles, high_first), cycles = 0; } while (0)

// Where the operand is, and the cycles that takes past kCycles
#define IN_BANK0(at) (lo = (at) & 0xffff, hi = (lo + 1) & 0xffff)
#define ANYWHERE(at) (lo = (at) & 0xffffff, hi = (lo + 1) & 0xffffff)
#define DIRECT (bus = op[1], cycles += (d & 0xff) != 0)
#define POINTER(at) do { uint32_t t_; IN_BANK0(at); READ16(t_, lo, hi); pointer = t_, bus = t_ >> 8; } while (0)
#define POINTER24(at) do { uint32_t t_; POINTER(at); READ8(t_, (lo + 2) & 0xffff); pointer |= t_ << 16, bus = t_; } while (0)
#define CROSSING(base, index, writes) (cycles += !(writes) && (!X8 || (((base) + (index)) ^ (base)) >> 8))
#define ADR_DP(w) (DIRECT, IN_BANK0(d + op[1]))
#define ADR_DPX(w) (DIRECT, IN_BANK0(d + op[1] + x))
#define ADR_DPY(w) (DIRECT, IN_BANK0(d + op[1] + y))
#define ADR_SR(w) (bus = op[1], IN_BANK0(s + op[1]))
#define ADR_ABS(w) (bus = op[2], ANYWHERE(db + WORD(op + 1)))
#define ADR_ABX(w) (bus = op[2], CROSSING(WORD(op + 1), x, w), ANYWHERE(db + WORD(op + 1) + x))
#define ADR_ABY(w) (bus = op[2], CROSSING(WORD(op + 1), y, w), ANYWHERE(db + WORD(op + 1) + y))
#define ADR_ABL(w) (bus = op[3], ANYWHERE(WORD(op + 1) | (uint32_t)op[3] << 16))
#define ADR_ALX(w) (bus = op[3], ANYWHERE((WORD(op + 1) | (uint32_t)op[3] << 16) + x))
#define ADR_IDP(w) do { DIRECT; POINTER(d + op[1]); ANYWHERE(db + pointer); } while (0)
#define ADR_IDX(w) do { DIRECT; POINTER(d + op[1] + x); ANYWHERE(db + pointer); } while (0)
#define ADR_IDY(w) do { DIRECT; POINTER(d + op[1]); CROSSING(pointer, y, w); ANYWHERE(db + pointer + y); } while (0)
#define ADR_ISY(w) do { bus = op[1]; POINTER(s + op[1]); ANYWHERE(db + pointer + y); } while (0)
#define ADR_IDL(w) do { DIRECT; POINTER24(d + op[1]); ANYWHERE(pointer); } while (0)
#define ADR_ILY(w) do { DIRECT; POINTER24(d + op[1]); ANYWHERE(pointer + y); } while (0)

#define NEXT(length) { pc = (pc + (length)) & 0xffff; break; }
#define SET_NZ(value, byte) do { const uint32_t t_ = (value); \
    if (byte) n = t_ << 8, z = t_ & 0xff; else n = t_, z = t_ & 0xffff; } while (0)
#define SET_A(value) do { const uint32_t t2_ = (value); \
    if (M8) a = (a & 0xff00) | (t2_ & 0xff); else a = t2_ & 0xffff; SET_NZ(t2_, M8); } while (0)
#define SET_INDEX(reg, value) do { reg = (value) & (X8 ? 0xff : 0xffff); SET_NZ(reg, X8); } while (0)
#define LOAD(to, byte) do { cycles += !(byte); if (byte) READ8(to, lo); else READ16(to, lo, hi); } while (0)
#define STORE(value, byte) do { cycles += !(byte); if (byte) WRITE8(lo, value); else WRITE16(lo, hi, value, false); } while (0)

#define A_ (M8 ? a & 0xff : a)
#define DO_ORA() SET_A(A_ | value)
#define DO_AND() SET_A(A_ & value)
#define DO_EOR() SET_A(A_ ^ value)
#define DO_LDA() SET_A(value)
#define COMPARE(reg, byte) do { const uint32_t r_ = ((reg) & ((byte) ? 0xff : 0xffff)) + (value ^ ((byte) ? 0xff : 0xffff)) + 1; \
    c = r_ >> ((byte) ? 8 : 16); SET_NZ(r_, byte); } while (0)
#define DO_CMP() COMPARE(a, M8)
#define DO_BIT() do { z = A_ & value, n = M8 ? value << 8 : value, v = value >> (M8 ? 6 : 14) & 1; } while (0)
#define DO_BITI() (z = A_ & value)
#define DO_LDX() SET_INDEX(x, value)
#define DO_LDY() SET_INDEX(y, value)
#define DO_CPX() COMPARE(x, X8)
#define DO_CPY() COMPARE(y, X8)

#define READS(code, MODE, length, DO, byte) case code: MODE(0); LOAD(value, byte); DO(); NEXT(length)
#define WRITES(code, MODE, length, reg, byte) case code: MODE(1); STORE(reg, byte); NEXT(length)
#define IMMEDIATE(code, DO, byte) case code: cycles += !(byte); value = (byte) ? op[1] : WORD(op + 1); DO(); NEXT((byte) ? 2 : 3)
#define ALU(base, DO) \
  READS(base + 0x01, ADR_IDX, 2, DO, M8) READS(base + 0x03, ADR_SR, 2, DO, M8) READS(base + 0x05, ADR_DP, 2, DO, M8) \
  READS(base + 0x07, ADR_IDL, 2, DO, M8) IMMEDIATE(base + 0x09, DO, M8) READS(base + 0x0d, ADR_ABS, 3, DO, M8) \
  READS(base + 0x0f, ADR_ABL, 4, DO, M8) READS(base + 0x11, ADR_IDY, 2, DO, M8) READS(base + 0x12, ADR_IDP, 2, DO, M8) \
  READS(base + 0x13, ADR_ISY, 2, DO, M8) READS(base + 0x15, ADR_DPX, 2, DO, M8) READS(base + 0x17, ADR_ILY, 2, DO, M8) \
  READS(base + 0x19, ADR_ABY, 3, DO, M8) READS(base + 0x1d, ADR_ABX, 3, DO, M8) READS(base + 0x1f, ADR_ALX, 4, DO, M8)

// Read, change, write back, a word's high byte first
#define MODIFIES(code, MODE, length, DO) case code: MODE(1); \
  if (M8) READ8(value, lo); else { cycles += 2; READ16(value, lo, hi); } \
  DO(); if (M8) WRITE8(lo, result); else WRITE16(lo, hi, result, true); NEXT(length)
#define TOP (M8 ? 7 : 15)
#define DO_ASL() (result = value << 1, c = result >> (TOP + 1) & 1, SHIFTED)
#define DO_ROL() (result = value << 1 | c, c = result >> (TOP + 1) & 1, SHIFTED)
#define DO_LSR() (result = value >> 1, c = value & 1, SHIFTED)
#define DO_ROR() (result = value >> 1 | c << TOP, c = value & 1, SHIFTED)
#define DO_INC() (result = value + 1, SHIFTED)
#define DO_DEC() (result = value - 1, SHIFTED)
#define SHIFTED (n = M8 ? result << 8 : result, z = result & (M8 ? 0xff : 0xffff))
#define DO_TSB() (z = A_ & value, result = value | A_)
#define DO_TRB() (z = A_ & value, result = value & ~A_)
#define SHIFTS(base, DO) MODIFIES(base + 0x06, ADR_DP, 2, DO) MODIFIES(base + 0x0e, ADR_ABS, 3, DO) \
  MODIFIES(base + 0x16, ADR_DPX, 2, DO) MODIFIES(base + 0x1e, ADR_ABX, 3, DO)
#define ON_A(code, DO) case code: value = A_; DO(); a = M8 ? (a & 0xff00) | (result & 0xff) : result & 0xffff; NEXT(1)

#define BRANCH(code, when) case code: pc = (pc + 2) & 0xffff; \
  if (when) cycles++, pc = (pc + (uint32_t)(int8_t)op[1]) & 0xffff; break;
#define PUSH8(value) do { WRITE8(s, value); s = (s - 1) & 0xffff; if (UNLIKELY(f->e)) s = 0x100 | (s & 0xff); } while (0)
#define PUSH16(value) do { const uint32_t w_ = (value); PUSH8(w_ >> 8); PUSH8(w_ & 0xff); } while (0)
#define PULL8(to) do { s = (s + 1) & 0xffff; if (UNLIKELY(f->e)) s = 0x100 | (s & 0xff); READ8(to, s); } while (0)
#define PULL16(to) do { uint32_t l_, h_; PULL8(l_); PULL8(h_); to = l_ | h_ << 8; } while (0)
#define SET_BANK(value) (pb = (value) << 16, f->pb = pb)
// A return past where the stack was at the start ends the call
#define RETURNED if (f->calls && ((s - f->entry_s - 1) & 0xffff) < 0x7fff) { f->done = true; goto leave; }

#define SAVE (f->a = a, f->x = x, f->y = y, f->s = s, f->d = d, f->pc = pc, f->db = db, f->n = n, f->z = z, f->c = c, \
  f->v = v, f->cycles = cycles)
#define RESTORE (a = f->a, x = f->x, y = f->y, s = f->s, d = f->d, pc = f->pc, db = f->db, n = f->n, z = f->z, c = f->c, \
  v = f->v, cycles = f->cycles)
// The flags from a byte; another of the four goes on if the widths changed
#define NEW_FLAGS(p) do { const uint32_t p_ = (p); SAVE; set_flags(f, p_); if (f->m8 != M8 || f->x8 != X8) return; RESTORE; } while (0)
#define VECTOR(native, emulated) do { const uint32_t at_ = f->e ? (emulated) : (native); uint32_t t_; \
  cycles += !f->e; f->i = 1, f->dec = 0; SET_BANK(0u); READ16(t_, at_, at_ + 1); pc = t_; } while (0)
#endif

static void RUN(Fast *f) {
  uint32_t a, x, y, s, d, pc, pb = f->pb, db, n, z, c, v, cycles;
  uint32_t lo, hi, pointer, bus = 0, value = 0, result;
  const uint32_t limit = f->limit, stop_pc = f->stop_pc;
  const uint8_t *code = NULL;
  uint32_t code_page = kNever;
  uint8_t apart[4];
  RESTORE;
  for (;;) {
    const uint32_t at = pb | pc;
    if (UNLIKELY(cycles >= limit)) break;
    if (UNLIKELY(at == stop_pc) && g_ram[f->stop_flag] == f->stop_value) { f->done = true; break; }
    if (at >> 13 != code_page) code_page = at >> 13, code = READ_PAGE(at);
    const uint8_t *const op = LIKELY(code && (pc & 0x1fff) <= 0x1ffc) ? code + (pc & 0x1fff) : slow_fetch(f, pc, apart);
    cycles += kCycles[op[0]];
    switch (op[0]) {
      ALU(0x00, DO_ORA)
      ALU(0x20, DO_AND)
      ALU(0x40, DO_EOR)
      ALU(0xa0, DO_LDA)
      ALU(0xc0, DO_CMP)
      case 0x61: case 0x63: case 0x65: case 0x67: case 0x69: case 0x6d: case 0x6f: case 0x71: case 0x72: case 0x73:
      case 0x75: case 0x77: case 0x79: case 0x7d: case 0x7f:
      case 0xe1: case 0xe3: case 0xe5: case 0xe7: case 0xe9: case 0xed: case 0xef: case 0xf1: case 0xf2: case 0xf3:
      case 0xf5: case 0xf7: case 0xf9: case 0xfd: case 0xff: {
        static const uint8_t lengths[32] = { [0x01] = 2, [0x03] = 2, [0x05] = 2, [0x07] = 2, [0x09] = M8 ? 2 : 3,
          [0x0d] = 3, [0x0f] = 4, [0x11] = 2, [0x12] = 2, [0x13] = 2, [0x15] = 2, [0x17] = 2, [0x19] = 3, [0x1d] = 3, [0x1f] = 4 };
        switch (op[0] & 0x1f) {
          case 0x01: ADR_IDX(0); break;
          case 0x03: ADR_SR(0); break;
          case 0x05: ADR_DP(0); break;
          case 0x07: ADR_IDL(0); break;
          case 0x09: value = M8 ? op[1] : WORD(op + 1); cycles += !M8; goto ready;
          case 0x0d: ADR_ABS(0); break;
          case 0x0f: ADR_ABL(0); break;
          case 0x11: ADR_IDY(0); break;
          case 0x12: ADR_IDP(0); break;
          case 0x13: ADR_ISY(0); break;
          case 0x15: ADR_DPX(0); break;
          case 0x17: ADR_ILY(0); break;
          case 0x19: ADR_ABY(0); break;
          case 0x1d: ADR_ABX(0); break;
          case 0x1f: ADR_ALX(0); break;
        }
        LOAD(value, M8);
      ready:;
        const uint32_t old = A_, subtract = op[0] >> 7, ones = M8 ? 0xff : 0xffff;
        uint32_t sum;
        if (UNLIKELY(f->dec)) {
          f->c = c;
          sum = subtract ? decimal_subtract(old, value, &f->c, &f->v, M8) : decimal_add(old, value, &f->c, &f->v, M8);
          c = f->c, v = f->v;
        } else {
          if (subtract) value ^= ones;
          sum = old + value + c;
          v = (~(old ^ value) & (old ^ sum)) >> TOP & 1;
          c = sum >> (TOP + 1);
        }
        SET_A(sum & ones);
        NEXT(lengths[op[0] & 0x1f])
      }

      WRITES(0x81, ADR_IDX, 2, a, M8) WRITES(0x83, ADR_SR, 2, a, M8) WRITES(0x85, ADR_DP, 2, a, M8)
      WRITES(0x87, ADR_IDL, 2, a, M8) WRITES(0x8d, ADR_ABS, 3, a, M8) WRITES(0x8f, ADR_ABL, 4, a, M8)
      WRITES(0x91, ADR_IDY, 2, a, M8) WRITES(0x92, ADR_IDP, 2, a, M8) WRITES(0x93, ADR_ISY, 2, a, M8)
      WRITES(0x95, ADR_DPX, 2, a, M8) WRITES(0x97, ADR_ILY, 2, a, M8) WRITES(0x99, ADR_ABY, 3, a, M8)
      WRITES(0x9d, ADR_ABX, 3, a, M8) WRITES(0x9f, ADR_ALX, 4, a, M8)
      WRITES(0x86, ADR_DP, 2, x, X8) WRITES(0x8e, ADR_ABS, 3, x, X8) WRITES(0x96, ADR_DPY, 2, x, X8)
      WRITES(0x84, ADR_DP, 2, y, X8) WRITES(0x8c, ADR_ABS, 3, y, X8) WRITES(0x94, ADR_DPX, 2, y, X8)
      WRITES(0x64, ADR_DP, 2, 0, M8) WRITES(0x74, ADR_DPX, 2, 0, M8) WRITES(0x9c, ADR_ABS, 3, 0, M8)
      WRITES(0x9e, ADR_ABX, 3, 0, M8)

      IMMEDIATE(0xa2, DO_LDX, X8) READS(0xa6, ADR_DP, 2, DO_LDX, X8) READS(0xae, ADR_ABS, 3, DO_LDX, X8)
      READS(0xb6, ADR_DPY, 2, DO_LDX, X8) READS(0xbe, ADR_ABY, 3, DO_LDX, X8)
      IMMEDIATE(0xa0, DO_LDY, X8) READS(0xa4, ADR_DP, 2, DO_LDY, X8) READS(0xac, ADR_ABS, 3, DO_LDY, X8)
      READS(0xb4, ADR_DPX, 2, DO_LDY, X8) READS(0xbc, ADR_ABX, 3, DO_LDY, X8)
      IMMEDIATE(0xe0, DO_CPX, X8) READS(0xe4, ADR_DP, 2, DO_CPX, X8) READS(0xec, ADR_ABS, 3, DO_CPX, X8)
      IMMEDIATE(0xc0, DO_CPY, X8) READS(0xc4, ADR_DP, 2, DO_CPY, X8) READS(0xcc, ADR_ABS, 3, DO_CPY, X8)
      READS(0x24, ADR_DP, 2, DO_BIT, M8) READS(0x2c, ADR_ABS, 3, DO_BIT, M8) READS(0x34, ADR_DPX, 2, DO_BIT, M8)
      READS(0x3c, ADR_ABX, 3, DO_BIT, M8)
      IMMEDIATE(0x89, DO_BITI, M8)

      SHIFTS(0x00, DO_ASL) SHIFTS(0x20, DO_ROL) SHIFTS(0x40, DO_LSR) SHIFTS(0x60, DO_ROR)
      SHIFTS(0xc0, DO_DEC) SHIFTS(0xe0, DO_INC)
      MODIFIES(0x04, ADR_DP, 2, DO_TSB) MODIFIES(0x0c, ADR_ABS, 3, DO_TSB)
      MODIFIES(0x14, ADR_DP, 2, DO_TRB) MODIFIES(0x1c, ADR_ABS, 3, DO_TRB)
      ON_A(0x0a, DO_ASL) ON_A(0x2a, DO_ROL) ON_A(0x4a, DO_LSR) ON_A(0x6a, DO_ROR) ON_A(0x1a, DO_INC) ON_A(0x3a, DO_DEC)

      case 0xe8: SET_INDEX(x, x + 1); NEXT(1)
      case 0xca: SET_INDEX(x, x - 1); NEXT(1)
      case 0xc8: SET_INDEX(y, y + 1); NEXT(1)
      case 0x88: SET_INDEX(y, y - 1); NEXT(1)
      case 0xaa: SET_INDEX(x, a); NEXT(1)
      case 0xa8: SET_INDEX(y, a); NEXT(1)
      case 0x8a: SET_A(x); NEXT(1)
      case 0x98: SET_A(y); NEXT(1)
      case 0x9b: SET_INDEX(y, x); NEXT(1)
      case 0xbb: SET_INDEX(x, y); NEXT(1)
      case 0xba: SET_INDEX(x, s); NEXT(1)
      case 0x9a: s = f->e ? 0x100 | (x & 0xff) : x; NEXT(1)
      case 0x1b: s = a; NEXT(1)
      case 0x3b: a = s; SET_NZ(a, 0); NEXT(1)
      case 0x5b: d = a; SET_NZ(d, 0); NEXT(1)
      case 0x7b: a = d; SET_NZ(a, 0); NEXT(1)
      case 0xeb: a = a >> 8 | (a & 0xff) << 8; SET_NZ(a, 1); NEXT(1)
      case 0xea: NEXT(1)
      case 0x42: NEXT(2)

      BRANCH(0x10, !(n & 0x8000)) BRANCH(0x30, n & 0x8000) BRANCH(0x50, !v) BRANCH(0x70, v)
      BRANCH(0x90, !c) BRANCH(0xb0, c) BRANCH(0xd0, z) BRANCH(0xf0, !z)
      case 0x80: pc = (pc + 2 + (uint32_t)(int8_t)op[1]) & 0xffff; break;
      case 0x82: pc = (pc + 3 + WORD(op + 1)) & 0xffff; break;
      case 0x4c: pc = WORD(op + 1); break;
      case 0x5c: pc = WORD(op + 1); SET_BANK((uint32_t)op[3]); break;
      case 0x6c: bus = op[2]; POINTER(WORD(op + 1)); pc = pointer; break;
      case 0xdc: bus = op[2]; POINTER24(WORD(op + 1)); pc = pointer & 0xffff; SET_BANK(pointer >> 16); break;
      case 0x7c: {
        const uint32_t table = WORD(op + 1) + x;
        bus = op[2];
        READ16(pc, pb | (table & 0xffff), pb | ((table + 1) & 0xffff));
        break;
      }
      case 0xfc: {
        // The operand's high byte is fetched after the push, which may have written it
        uint32_t table = op[1], high;
        PUSH16((pc + 2) & 0xffff);
        READ8(high, pb | ((pc + 2) & 0xffff));
        table += (high << 8) + x;
        READ16(pc, pb | (table & 0xffff), pb | ((table + 1) & 0xffff));
        break;
      }
      case 0x20: { const uint32_t to = WORD(op + 1); PUSH16((pc + 2) & 0xffff); pc = to; break; }
      case 0x22: {
        const uint32_t to = WORD(op + 1);
        uint32_t bank;
        PUSH8(pb >> 16);
        READ8(bank, pb | ((pc + 3) & 0xffff));  // fetched after that push, which may have written it
        PUSH16((pc + 3) & 0xffff);
        pc = to;
        SET_BANK(bank);
        break;
      }
      case 0x60: PULL16(pc); pc = (pc + 1) & 0xffff; RETURNED; break;
      case 0x6b: { uint32_t bank; PULL16(pc); pc = (pc + 1) & 0xffff; PULL8(bank); SET_BANK(bank); RETURNED; break; }
      case 0x40: {
        uint32_t p, bank;
        cycles += !f->e;
        PULL8(p);
        SAVE; set_flags(f, p); RESTORE;
        PULL16(pc);
        if (!f->e) { PULL8(bank); SET_BANK(bank); }
        RETURNED;
        if (f->m8 != M8 || f->x8 != X8) { SAVE; return; }
        break;
      }
      case 0x00: case 0x02: {
        const uint32_t cop = op[0];
        if (!f->e) PUSH8(pb >> 16);
        PUSH16((pc + 2) & 0xffff);
        SAVE;
        PUSH8(flags_of(f) | (f->e && !cop ? 0x10 : 0));
        if (cop) VECTOR(0xffe4, 0xfff4); else VECTOR(0xffe6, 0xfffe);
        break;
      }

      case 0x48: cycles += !M8; if (M8) PUSH8(a & 0xff); else PUSH16(a); NEXT(1)
      case 0xda: cycles += !X8; if (X8) PUSH8(x); else PUSH16(x); NEXT(1)
      case 0x5a: cycles += !X8; if (X8) PUSH8(y); else PUSH16(y); NEXT(1)
      case 0x68: cycles += !M8; if (M8) PULL8(value); else PULL16(value); SET_A(value); NEXT(1)
      case 0xfa: cycles += !X8; if (X8) PULL8(value); else PULL16(value); SET_INDEX(x, value); NEXT(1)
      case 0x7a: cycles += !X8; if (X8) PULL8(value); else PULL16(value); SET_INDEX(y, value); NEXT(1)
      case 0x8b: PUSH8(db >> 16); NEXT(1)
      case 0xab: PULL8(value); db = value << 16; SET_NZ(value, 1); NEXT(1)
      case 0x4b: PUSH8(pb >> 16); NEXT(1)
      case 0x0b: PUSH16(d); NEXT(1)
      case 0x2b: PULL16(d); SET_NZ(d, 0); NEXT(1)
      case 0xf4: PUSH16(WORD(op + 1)); NEXT(3)
      case 0x62: PUSH16((pc + 3 + WORD(op + 1)) & 0xffff); NEXT(3)
      case 0xd4: DIRECT; POINTER(d + op[1]); PUSH16(pointer); NEXT(2)
      case 0x08: SAVE; PUSH8(flags_of(f)); NEXT(1)
      case 0x28: PULL8(value); pc = (pc + 1) & 0xffff; NEW_FLAGS(value); break;
      case 0xc2: pc = (pc + 2) & 0xffff; SAVE; NEW_FLAGS(flags_of(f) & ~(uint32_t)op[1]); break;
      case 0xe2: pc = (pc + 2) & 0xffff; SAVE; NEW_FLAGS(flags_of(f) | op[1]); break;
      case 0xfb: {
        const uint32_t e = f->e;
        f->e = (uint8_t)c, c = e, pc = (pc + 1) & 0xffff;
        SAVE;
        NEW_FLAGS(flags_of(f));
        break;
      }
      case 0x18: c = 0; NEXT(1)
      case 0x38: c = 1; NEXT(1)
      case 0xb8: v = 0; NEXT(1)
      case 0x58: f->i = 0; NEXT(1)
      case 0x78: f->i = 1; NEXT(1)
      case 0xd8: f->dec = 0; NEXT(1)
      case 0xf8: f->dec = 1; NEXT(1)

      case 0x44: case 0x54: {  // a byte each time round
        const uint32_t step = op[0] == 0x54 ? 1 : 0xffff, from = (uint32_t)op[2] << 16, to = (uint32_t)op[1] << 16;
        db = to, bus = op[2];
        READ8(value, from | x);
        WRITE8(to | y, value);
        a = (a - 1) & 0xffff;
        x = (x + step) & (X8 ? 0xff : 0xffff), y = (y + step) & (X8 ? 0xff : 0xffff);
        if (a == 0xffff) pc = (pc + 3) & 0xffff;
        break;
      }
      case 0xcb: case 0xdb: Die("the game halted the processor");
    }
  }
leave:
  SAVE;
}
#undef M8
#undef X8
#undef RUN
