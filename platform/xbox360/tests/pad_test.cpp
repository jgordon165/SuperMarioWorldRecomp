// pad_map.h: every button, the triggers and the stick's eight directions.
#include "pad_map.h"

#include <cstdio>

static int failures = 0;
static void check(const char *what, uint16_t got, uint16_t want) {
    if (got != want) { std::printf("%s: %03x, not %03x\n", what, got, want); failures++; }
}

int main() {
    using namespace x360;
    auto buttons = [](uint16_t bits) { Pad p; p.buttons = bits; return snes_pad(p); };
    auto stick = [](int x, int y) { Pad p; p.lx = int16_t(x); p.ly = int16_t(y); return snes_pad(p); };
    check("A jumps", buttons(kA), SMW_B);
    check("X runs", buttons(kX), SMW_Y);
    check("B spins", buttons(kB), SMW_A);
    check("Y", buttons(kY), SMW_X);
    check("Start", buttons(kStart), SMW_START);
    check("Back", buttons(kBack), SMW_SELECT);
    check("LB", buttons(kLeftShoulder), SMW_L);
    check("RB", buttons(kRightShoulder), SMW_R);
    check("D-pad", buttons(kDpadUp | kDpadRight), SMW_UP | SMW_RIGHT);
    check("left and right", buttons(kDpadLeft | kDpadRight), 0);
    Pad triggers; triggers.left_trigger = 255; triggers.right_trigger = 20;
    check("triggers", snes_pad(triggers), SMW_L);
    check("rest", stick(900, -700), 0);
    check("right", stick(32767, 0), SMW_RIGHT);
    check("left", stick(-32768, 0), SMW_LEFT);
    check("up", stick(0, 32767), SMW_UP);
    check("down", stick(0, -32768), SMW_DOWN);
    check("up right", stick(23000, 23000), SMW_UP | SMW_RIGHT);
    check("mostly right", stick(32000, 9000), SMW_RIGHT);
    check("down left corner", stick(-32768, -32768), SMW_DOWN | SMW_LEFT);
    std::printf(failures ? "%d failed\n" : "pad_test: ok\n", failures);
    return failures != 0;
}
