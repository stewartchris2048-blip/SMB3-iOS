# Installer

`SMB3-Setup.exe` is the public installer (also on the [Releases](../../releases) page).

- It contains **no part of the game**. You pick your own Super Mario Bros. 3 ROM
  (a `.nes` or a `.zip` with it inside); the setup checks it (CRC-32 of PRG+CHR),
  then installs the game with shortcuts and an uninstaller.
- The game program in this public build runs the original 6502 code through the
  built-in interpreter (`src/native_stub.c` instead of `gen/native/`), because the
  recompiled C is generated from the ROM and can't be shared. It plays the same.
- To get the recompiled version, build it yourself from this repo with your own ROM:
  `make gen ROM=your.nes && make windows`, then `cd setup && make windows`.

How the public build was made (Linux, mingw-w64, SDL2 MinGW dev package in `../deps`):

```sh
# game exe without any generated code
x86_64-w64-mingw32-gcc -O2 -fwrapv -w -Isrc -I$SDLW/include/SDL2 -Dmain=SDL_main \
  src/nes.c src/main.c src/frontend.c src/icon.c src/native_stub.c build/win/smb3.res.o \
  -o build/rel/SMB3.exe -L$SDLW/lib -lmingw32 -lSDL2main -Wl,-Bstatic -lSDL2 -Wl,-Bdynamic ... -mwindows -static
# installer around it
cd setup && make windows DEFS='-DGAME_SMB3 -DINTERP_ONLY -DBG_FILE="\"art/smb3_bg.rgb\"" -DICON_FILE="\"art/smb3_icon112.rgba\"" -DPAYLOAD_FILE="\"../build/rel/SMB3.exe\"" -DREADME_FILE="\"player_README.txt\""'
```

SHA-256 of `SMB3-Setup.exe`:
`312233f3a7a211c559c290e7fc8fa5f474a55614f5276c5f9043b8769675f74d`
