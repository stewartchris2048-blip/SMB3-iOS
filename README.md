# smb3-native-recomp

A static recompiler and runtime that turns the 6502 code of an NES MMC3
cartridge (built and tested with *Super Mario Bros. 3*) into C, and compiles it
into a native Windows program with an SDL2 frontend.

**No game data is included.** You need your own ROM dump. The build reads it to
generate code, and the program loads it at runtime from its own folder.

## How it works
- `tools/ops6502.py` is the single definition of every 6502 instruction. It
  generates the fallback interpreter (`gen/cpu_interp.inc`) and is used by the
  recompiler, so both always agree.
- `tools/lift6502.py` lifts each PRG bank (per 8 KB window it's mapped into)
  to a C function with a label per instruction; branches and jumps inside the
  bank become `goto`s. Code is found from an optional execution profile
  (`trace.bin`, written by the TRACE harness build) plus recursive descent from
  every call/jump target and `DynJump` jump table.
- `src/nes.c` is the machine: bus, MMC3, scanline PPU, APU with box-filtered
  mixing, controllers, and the dispatcher that runs native code or falls back
  to the interpreter.
- `src/frontend.c` is the window, settings menu (F12), aspect ratios,
  resolutions and controller support.
- `setup/` is a setup program that checks your ROM (CRC-32 of PRG+CHR) and installs your build.

Verification: frames were compared with the cynes emulator, and native
builds are checked byte-for-byte against the interpreter build (frames + RAM
every frame) with scripted input.

## Build (Linux host, cross-compiling for Windows)
    make gen ROM=path/to/your.nes      # writes gen/native/*.c from your ROM
    make linux                         # build/smb3native
    make windows                       # build/SMB3.exe (needs MinGW + SDL2 dev)

Optional profile: build `src/harness.c` with `-DTRACE`, run it with scripted
inputs to produce `trace.bin`, then `make gen` again.

## Controls
WASD move, K/Space jump, J/Left Shift run, Enter start, Backspace select.
Player 2: arrows + Num 2/Num 1. Controllers: pad 1 = P1, pad 2 = P2.

## Download
The public installer is on the **Releases** page and in [`installer/`](installer). It contains no game code:
you pick your own ROM, it checks it and installs the game. See [installer/README.md](installer/README.md).

## Setup program
After `make windows`, run `make windows` in `setup/` to build `setup/build/SMB3-Setup.exe`.
It embeds your build, so it's for your own PC only.

## Legal
Super Mario Bros. is a trademark of Nintendo. This project isn't affiliated with or
endorsed by Nintendo. No ROM or code generated from the ROM is included (`gen/native/`
and `*.nes` are git-ignored). The icon and installer art are original.

Third-party: `setup/third_party/puff.c` (zlib license, Mark Adler); `menufont.h` glyphs
from DejaVu Sans (Bitstream Vera / DejaVu license); SDL2 (zlib license) is used at build time.
