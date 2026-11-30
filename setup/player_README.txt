SUPER MARIO BROS. 3 - native Windows edition
============================================

Double-click SMB3.exe. Nothing to install, no DLLs needed.

The game's code was statically recompiled from the cartridge's 6502 machine
code into C, then compiled into a normal Windows program. The program reads
your own ROM file (the .nes in this folder) when it starts; keep the two
together. Any code path the recompiler didn't see runs through a built-in
interpreter that uses exactly the same instruction definitions, so the game
behaves the same either way.

SETTINGS (press F12, or the PS button on a controller)
  Display:  windowed / borderless fullscreen / exclusive fullscreen,
            window size, fullscreen resolution, aspect ratio
            (4:3 original, 16:9, 16:10, fill screen, square pixels),
            sharp or smooth scaling, pixel-perfect scaling, VSync
  Sound:    master volume
  Controls: shows the full layout
  Settings are saved in smb3native.ini next to the exe.
  Alt+Enter toggles fullscreen.

CONTROLS
  Player 1 (Mario)   keyboard: W A S D move, K or Space = jump (A),
                     J or Left Shift = run / fireball (B),
                     Enter = Start / pause, Backspace = Select
  Player 2 (Luigi)   keyboard: arrow keys, Num 2 / Right Ctrl = jump,
                     Num 1 / Right Shift = run, Num Enter = Start
  Controllers:       1st pad = Player 1, 2nd pad = Player 2
                     Cross/Circle = jump, Square/Triangle = run,
                     R2/L2 = run, Options = Start, Share = Select,
                     left stick or D-pad to move

For personal use with your own copy of the game.
