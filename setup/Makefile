# Setup program for the native Super Mario Bros. 3 build: build/SMB3-Setup.exe
# Build the game first ("make windows" in the repo root). The setup embeds ../build/SMB3.exe,
# which contains code generated from your copy of the game, so the setup is for your own PC only.
SDLW  ?= ../../deps/SDL2-2.30.9/x86_64-w64-mingw32
SRC   := src/setup.c third_party/puff.c
DEFS  := -DGAME_SMB3 -DBG_FILE='"art/smb3_bg.rgb"' -DICON_FILE='"art/smb3_icon112.rgba"' -DPAYLOAD_FILE='"../build/SMB3.exe"' -DREADME_FILE='"player_README.txt"'
CF    := -O2 -w -Isrc -Ithird_party
WLIBS := -L$(SDLW)/lib -lmingw32 -lSDL2main -Wl,-Bstatic -lSDL2 -Wl,-Bdynamic -lm -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 \
         -lole32 -loleaut32 -lshell32 -ladvapi32 -lcomdlg32 -ldinput8 -lsetupapi -lversion -luuid -mwindows -static-libgcc -static
ART   := art/smb3_bg.rgb art/smb3_icon112.rgba

windows: build/SMB3-Setup.exe
linux: build/smb3setup

$(ART): art/make_art.py
	cd art && python3 make_art.py
build/smb3setup: $(SRC) src/menufont.h src/music.h $(ART) ../build/SMB3.exe
	@mkdir -p build
	gcc $(CF) $(DEFS) $$(sdl2-config --cflags) -o $@ $(SRC) $$(sdl2-config --libs) -lm
build/setup.res.o: res/smb3setup.rc res/smb3.ico res/setup.manifest
	@mkdir -p build
	x86_64-w64-mingw32-windres -I res res/smb3setup.rc -O coff -o $@
build/SMB3-Setup.exe: $(SRC) src/menufont.h src/music.h $(ART) ../build/SMB3.exe build/setup.res.o
	x86_64-w64-mingw32-gcc $(CF) $(DEFS) -I$(SDLW)/include/SDL2 -Dmain=SDL_main -o $@ $(SRC) build/setup.res.o $(WLIBS)
	x86_64-w64-mingw32-strip $@

clean:
	rm -rf build art/*.rgb art/*.rgba art/*.png
.PHONY: windows linux clean
