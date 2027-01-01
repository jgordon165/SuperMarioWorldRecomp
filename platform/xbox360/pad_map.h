// Xbox 360 controller to SNES pad, without xsdk so the host tests run it (tests/pad_test.cpp). The layout is by
// position, as the SNES's four face buttons sit: A jumps (B), X runs (Y), B spins (A), Y is X; the triggers are the
// shoulders too, and the left stick is the D-pad.
#pragma once
#include <cstdint>

#include "smw_host.h"

namespace x360 {

// XamInputGetState's button bits (xsdk/kernel.h, INPUT_GAMEPAD_*).
enum PadBit : uint16_t {
    kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008,
    kStart = 0x0010, kBack = 0x0020, kLeftThumb = 0x0040, kRightThumb = 0x0080,
    kLeftShoulder = 0x0100, kRightShoulder = 0x0200,
    kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000
};

struct Pad {
    uint16_t buttons = 0;
    uint8_t left_trigger = 0, right_trigger = 0;
    int16_t lx = 0, ly = 0;
};

constexpr uint8_t kTriggerPressed = 64;
constexpr int kStickDead = 12000; // of 32767

inline uint16_t snes_pad(const Pad &pad) {
    static const struct { uint16_t bit; uint16_t snes; } kMap[] = {
        { kDpadUp, SMW_UP }, { kDpadDown, SMW_DOWN }, { kDpadLeft, SMW_LEFT }, { kDpadRight, SMW_RIGHT },
        { kStart, SMW_START }, { kBack, SMW_SELECT }, { kLeftShoulder, SMW_L }, { kRightShoulder, SMW_R },
        { kA, SMW_B }, { kB, SMW_A }, { kX, SMW_Y }, { kY, SMW_X },
    };
    uint16_t out = 0;
    for (const auto &m : kMap)
        if (pad.buttons & m.bit) out |= m.snes;
    if (pad.left_trigger >= kTriggerPressed) out |= SMW_L;
    if (pad.right_trigger >= kTriggerPressed) out |= SMW_R;
    // Eight directions: an axis counts once it is past the dead zone and at least 0.41 (tan 22.5) of the other
    const int x = pad.lx, y = pad.ly;
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (int64_t(ax) * ax + int64_t(ay) * ay >= int64_t(kStickDead) * kStickDead) {
        if (ax * 100 >= ay * 41) out |= x < 0 ? SMW_LEFT : SMW_RIGHT;
        if (ay * 100 >= ax * 41) out |= y < 0 ? SMW_DOWN : SMW_UP; // XInput's Y is up-positive
    }
    // Opposite directions can't be held on a real pad, and the game misbehaves on them
    if ((out & (SMW_LEFT | SMW_RIGHT)) == (SMW_LEFT | SMW_RIGHT)) out &= uint16_t(~(SMW_LEFT | SMW_RIGHT));
    if ((out & (SMW_UP | SMW_DOWN)) == (SMW_UP | SMW_DOWN)) out &= uint16_t(~(SMW_UP | SMW_DOWN));
    return out;
}

} // namespace x360
