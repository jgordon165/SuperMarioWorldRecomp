#!/usr/bin/env python3
"""The picture shaders as the console runs them: compiled to Xenos microcode as the build does, then run a pixel at a
time by xost's simulator over pictures tests/picture_test.c dumped, against the engine's own pixels.

  picture_test SHADERS random 20 --dump DIR
  python3 tests/xenos_picture.py --xsdk extern/xsdk --shaders SHADERS DIR [--pixels 100]

picture_test checks every pixel, but of the GLSL as a PC compiles it; this checks some, of the microcode.
"""
import argparse
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("dumps", type=Path)
ap.add_argument("--xsdk", type=Path, default=Path(__file__).resolve().parents[1] / "extern/xsdk")
ap.add_argument("--shaders", type=Path, required=True, help="the build's shaders folder")
ap.add_argument("--pixels", type=int, default=100, help="pixels a picture")
args = ap.parse_args()
sys.path.insert(0, str(args.xsdk / "xenos-toolchain"))
import xdis.simulate as simulate  # noqa: E402
import xsc.native as native  # noqa: E402
from xasm.program import XSDK_REGISTERS  # noqa: E402

W, H, COPIES = 256, 224, 3
LINE = 32 * 4


def build(name):
    with tempfile.TemporaryDirectory() as d:
        spv = Path(d) / "shader.spv"
        subprocess.run(["glslang", "-V", str(args.shaders / name), "-o", str(spv)], check=True, stdout=subprocess.DEVNULL)
        container, manifest, _ = native.compile_spirv(spv.read_bytes(), XSDK_REGISTERS.pixel, XSDK_REGISTERS.vertex,
                                                      optimize=True)
    constants = {reg: list(values) for reg, values in manifest}
    constants[255] = [0.5, 0.5, 0.0, 0.0]  # xsdk's, for gl_FragCoord
    return container, constants


class Picture:
    def __init__(self, path):
        data, at = path.read_bytes(), 0

        def take(n):
            nonlocal at
            at += n
            return data[at - n:at]
        self.kind, self.copy, self.lines = take(H), take(H), take(H * LINE)
        self.sprites, self.masks, self.palettes = take(0x20000), take(0x20000), take(0x20000)
        self.video = [take(0x10000) for _ in range(COPIES)]
        self.want = struct.unpack(f"<{W * H}I", take(W * H * 4))
        assert at == len(data), path

    def fetch(self, y):
        def texel(coordinate, size):
            return min(max(int(coordinate * size), 0), size - 1)

        def sample(slot, uv):
            if slot == 1:
                i = texel(uv[1], 256) * LINE + texel(uv[0], 32) * 4
                return [b / 255.0 for b in self.lines[i:i + 4]]
            if slot == 4:
                word, = struct.unpack_from("<H", self.palettes, (texel(uv[1], 256) * 256 + texel(uv[0], 256)) * 2)
                return [(word & 31) / 31.0, (word >> 5 & 31) / 31.0, (word >> 10 & 31) / 31.0, 0.0]
            table, rows = {0: (self.video[self.copy[y]], 128), 2: (self.sprites, 256), 3: (self.masks, 256)}[slot]
            i = (texel(uv[1], rows) * 256 + texel(uv[0], 256)) * 2
            return [table[i] / 255.0, table[i + 1] / 255.0, 0.0, 1.0]
        return sample


shaders = [build("ppu_tiles.frag"), build("ppu_mode7.frag")]
rng, checked, wrong = random.Random(1), [0, 0], 0
for path in sorted(args.dumps.glob("*.bin")):
    picture = Picture(path)
    for _ in range(args.pixels):
        x, y = rng.randrange(W), rng.randrange(H)
        kind = picture.kind[y]
        if kind > 1:
            continue
        container, constants = shaders[kind]
        result = simulate.run(container, registers={0: [float(x), float(y), 0.0, 0.0]}, constants=constants,
                              texture_fetch=picture.fetch(y))
        color = next(iter(result.exports.values()))
        got = [round(c * 255) for c in color[:3]]
        want = picture.want[y * W + x]
        want = [want >> 16 & 255, want >> 8 & 255, want & 255]
        checked[kind] += 1
        if got != want:
            wrong += 1
            if wrong <= 10:
                print(f"{path.name} {x},{y} kind {kind}: {got}, not {want}")
print(f"{checked[0]} pixels of tiles and {checked[1]} of mode 7 on Xenos microcode; {wrong} wrong")
sys.exit(1 if wrong or not all(checked) else 0)
