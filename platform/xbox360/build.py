#!/usr/bin/env python3
"""Build default.xex for the Xbox 360 and lay out the folder for the console.

  python3 platform/xbox360/build.py                     the usual build: no ROM; the console runs the one in data/
  python3 platform/xbox360/build.py --rom smw.sfc       the game's program recompiled from your ROM into the .xex
  python3 platform/xbox360/build.py --generate-only DIR [--rom FILE | --cart FILE]
                                                        only funcs.h and, from a ROM, the recompiled program, into DIR

Run setup_xsdk.py once first. --rom also needs Rust (snesrecomp's analyzer is built by it) and takes the USA version.

The folder is build/package/SuperMarioWorld, and its .zip is beside it. No ROM is ever in it: yours goes in its data
folder as smw.sfc. A .xex built with --rom holds the game's code, so keep it and its package to yourself; the one
without a ROM holds none.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

HERE = Path(__file__).resolve().parent  # platform/xbox360
REPO = HERE.parents[1]
TOOLS = REPO / "snesrecomp/tools"
sys.path.insert(0, str(HERE))
import setup_xsdk  # noqa: E402

FOLDER = "SuperMarioWorld"
README = """Super Mario World for the Xbox 360, version {version}

{kind}

1. Copy this {folder} folder to a USB drive or the console's hard disk.
2. Put your own USA ROM in its data folder, named smw.sfc. (A .smc with a copier's header works too: rename it.)
3. Start default.xex from your dashboard (Aurora, XeXMenu, ...). The console must run unsigned code.

  D-pad / left stick    move                  A   jump
  X                     run, fireball, hold   B   spin jump
  Y                     SNES X (run too)      LB RB LT RT   look left / right (L, R)
  Start                 pause                 Back          Select (the item in reserve)

  left stick click      picture: 4:3, square pixels, full screen
  right stick click     smooth or sharp
  LT + right stick      frames a second, and what each takes
  LT + left stick       the picture drawn by the GPU (normal) or the CPU, to compare
  Back + Start, held    save and leave

Saves are in saves/. To leave to Aurora, put a dashboard.txt beside default.xex with the path of its .xex, as
usb:\\Aurora\\Aurora.xex. The log is default.log.
"""
KINDS = {
    "recompiled": "The game's program is recompiled from your ROM. This build holds the game's code: keep it to yourself.",
    "interpreted": "This build holds no game code or data: it runs the ROM you put in its data folder.",
}


def run(command, **kwargs):
    print("+ " + " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), check=True, **kwargs)


def generate(out, rom=None, cart=None):
    """funcs.h in out, and the program recompiled from rom (the game) or cart (tests/make_cart.py's)."""
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    python = [sys.executable, "-B"]
    if rom:
        # The engine's checks take an unheadered ROM
        data = rom.read_bytes()
        plain = out.with_name(out.name + "-rom.sfc")
        plain.write_bytes(data[512:] if len(data) % 1024 == 512 else data)
        try:
            run([*python, TOOLS / "regen_project.py", "--project-root", REPO, "--rom", plain, "--out-dir", out,
                 "--funcs-h", out / "funcs.h", "--no-tests"])
        finally:
            plain.unlink()
        return
    cfg = HERE / "tests/cart_cfg" if cart else REPO / "recomp"
    header = out.with_name(out.name + "-funcs.h")
    run([*python, TOOLS / "v2_sync_funcs_h.py", "--cfg-dir", cfg, "--out", header])
    if cart:
        run([*python, TOOLS / "v2_emit.py", "--rom", cart, "--cfg-dir", cfg, "--out-dir", out, "--cfg-roots",
             "--no-host-root-scan", "--host-alias-header", header])
    header.replace(out / "funcs.h")  # last: the emitter replaces the folder


def package(xex, xsdk, build, kind, version):
    out = build / "package"
    stage = out / FOLDER
    shutil.rmtree(stage, ignore_errors=True)
    for d in ("data", "licenses", "saves"):
        (stage / d).mkdir(parents=True)
    shutil.copy2(xex, stage / "default.xex")
    for source, name in ((REPO / "LICENSE", "SuperMarioWorldRecomp-LICENSE.txt"),
                         (REPO / "snesrecomp/LICENSE", "snesrecomp-LICENSE.txt"),
                         (HERE / "THIRD_PARTY.md", "THIRD_PARTY.md"),
                         (xsdk / "LICENSE", "xsdk-LICENSE.txt"),
                         (xsdk / "THIRD_PARTY_NOTICES.md", "xsdk-THIRD_PARTY_NOTICES.md")):
        shutil.copy2(source, stage / "licenses" / name)
    for core in ("audio", "mod", "persistence"):
        folder = REPO / f"snesrecomp/external/shared-cores/recomp-{core}-core"
        for path in [*folder.glob("LICENSE*.md"), folder / "LICENSE", *folder.glob("LICENSES/*")]:
            if path.is_file():
                shutil.copy2(path, stage / "licenses" / f"recomp-{core}-core-{path.name}")
    (stage / "README.txt").write_text(README.format(version=version, kind=KINDS[kind], folder=FOLDER), newline="\r\n")
    (stage / "data/PUT_SMW_SFC_HERE.txt").write_text(
        "Your own Super Mario World (USA) ROM goes here, named smw.sfc.\n", newline="\r\n")
    (stage / "saves/.keep").write_text("")
    archive = out / f"smw-{'recompiled-' if kind == 'recompiled' else ''}{version}-xbox360.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(stage.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(out))
    return archive


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = ap.add_mutually_exclusive_group()
    source.add_argument("--rom", type=Path, help="your USA ROM: recompile it into the .xex")
    source.add_argument("--cart", type=Path, help="a check without a ROM: recompile tests/make_cart.py's; not packaged")
    ap.add_argument("--generate-only", type=Path, metavar="DIR", help="write the generated files to DIR and stop")
    ap.add_argument("--build-dir", type=Path, default=HERE / "build")
    ap.add_argument("--xsdk", type=Path, default=HERE / "extern/xsdk")
    ap.add_argument("--toolchain", type=Path, default=setup_xsdk.default_toolchain())
    ap.add_argument("--version", default="0.0.0.0", help="four numbers")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    args = ap.parse_args()
    parts = args.version.split(".")
    if len(parts) != 4 or not all(p.isdigit() for p in parts):
        ap.error("--version takes four numbers")
    for rom in filter(None, (args.rom, args.cart)):
        if not rom.is_file():
            ap.error(f"no {rom}")
    rom, cart = (p.resolve() if p else None for p in (args.rom, args.cart))
    if not (TOOLS / "v2_emit.py").is_file():
        ap.error("snesrecomp is missing: git submodule update --init --recursive snesrecomp")
    if args.generate_only:
        generate(args.generate_only.resolve(), rom, cart)
        return
    xsdk, toolchain, build = args.xsdk.resolve(), args.toolchain.expanduser().resolve(), args.build_dir.resolve()
    for need in (xsdk / "build/libxsdk.a", setup_xsdk.compiler(toolchain)):
        if not need.is_file():
            ap.error(f"missing {need}: run python3 platform/xbox360/setup_xsdk.py")

    name = "recompiled" if rom else "cart" if cart else "interpreted"
    code, out = build / f"code-{name}", build / f"console-{name}"
    generate(code, rom, cart)
    env = dict(os.environ, PATH=str(toolchain / "bin") + os.pathsep + os.environ.get("PATH", ""))
    run(["cmake", "-S", HERE, "-B", out, "-G", "Ninja", f"-DCMAKE_TOOLCHAIN_FILE={xsdk / 'cmake/xsdk.cmake'}",
         f"-DXSDK_TOOLCHAIN={toolchain}", "-DCMAKE_BUILD_TYPE=Release", f"-DSMW_GENERATED_DIR={code}",
         f"-DSMW_X360_VERSION={args.version}", f"-DSMW_X360_KIND={name}"], env=env)
    run(["cmake", "--build", out, "--parallel", args.jobs, "--", "-k", "0"], env=env)  # every error at once
    xex = out / "default.xex"
    print(f"{xex}: {xex.stat().st_size // 1024} KB")
    if not cart:
        print(f"package: {package(xex, xsdk, build, name, args.version)}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"build: {error}")
