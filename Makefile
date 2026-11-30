# Build the recompiled Super Mario Bros. 3.
#   make gen        -> regenerate the interpreter and the lifted C (needs the ROM + trace.bin)
#   make linux      -> build/smb3native
#   make windows    -> build/SMB3.exe (SDL2 linked statically)
SDLW   ?= ../deps/SDL2-2.30.9/x86_64-w64-mingw32
ROM    ?= work/smb3.nes
NATIVE := $(wildcard gen/native/*.c)
CFLAGS := -O2 -fno-strict-aliasing -fwrapv -w -Isrc
HDRS   := src/nes.h src/frontend.h src/font.h src/menufont.h src/palette.h gen/cpu_interp.inc

RT   := nes main frontend icon
LOBJ := $(patsubst gen/native/%.c,build/lin/%.o,$(NATIVE)) $(RT:%=build/lin/%.o)
WOBJ := $(patsubst gen/native/%.c,build/win/%.o,$(NATIVE)) $(RT:%=build/win/%.o) build/win/smb3.res.o

linux: build/smb3native
windows: build/SMB3.exe

gen:
	python3 tools/ops6502.py gen/cpu_interp.inc
	rm -rf gen/native && python3 tools/lift6502.py $(ROM) trace.bin gen/native

build/lin/%.o: gen/native/%.c src/nes.h
	@mkdir -p build/lin
	gcc -O1 -fwrapv -w -Isrc -c $< -o $@
build/lin/%.o: src/%.c $(HDRS)
	@mkdir -p build/lin
	gcc $(CFLAGS) $(shell sdl2-config --cflags) -c $< -o $@
build/smb3native: $(LOBJ)
	gcc -o $@ $^ $(shell sdl2-config --libs) -lm

build/win/%.o: gen/native/%.c src/nes.h
	@mkdir -p build/win
	x86_64-w64-mingw32-gcc -O1 -fwrapv -w -Isrc -c $< -o $@
build/win/%.o: src/%.c $(HDRS)
	@mkdir -p build/win
	x86_64-w64-mingw32-gcc $(CFLAGS) -I$(SDLW)/include/SDL2 -Dmain=SDL_main -c $< -o $@
build/win/smb3.res.o: res/smb3.rc res/smb3.ico
	@mkdir -p build/win
	x86_64-w64-mingw32-windres -I res res/smb3.rc -O coff -o $@
build/SMB3.exe: $(WOBJ)
	x86_64-w64-mingw32-gcc -o $@ $^ -L$(SDLW)/lib -lmingw32 -lSDL2main -Wl,-Bstatic -lSDL2 -Wl,-Bdynamic \
	  -lm -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lshell32 -ladvapi32 -ldinput8 \
	  -lsetupapi -lversion -luuid -mwindows -static-libgcc -static
	x86_64-w64-mingw32-strip $@

clean:
	rm -rf build
.PHONY: linux windows gen clean
