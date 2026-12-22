PLANET HARRIERS - RECOMP (Windows x64, Vulkan or DirectX 11)
============================================================
Made by Pocket_lucho with Claude.  https://buymeacoffee.com/pocket_lucho
Source code and licence (GPL v2): https://github.com/PocketLucho/Planet-Harriers---Recompilation

This package contains NO game code, graphics, sound or BIOS.

Getting started
---------------
1. Copy your MAME romset pharrier.zip (with the BIOS epr-23400a.ic94 inside) to the "roms" folder.
   With a split set (BIOS in a separate hikaru.zip), copy hikaru.zip there too.
2. Run BUILD_GAME.bat once. It downloads the llvm-mingw compiler (180 MB, first time only), reads
   the game program from your ROM, translates it to C and compiles it into ph_game.dll. It takes a
   few minutes. An internet connection is needed the first time.
3. Run PlanetHarriers-Recomp.exe.
Without step 2 the game runs on the interpreter (slower; the window title says so).
ph_game.dll comes from YOUR copy of the game: personal use only, do not distribute it.

Menus
-----
The launcher shows at start (Start game / Settings / Quit); it can be turned off in
Settings > System. In game, Esc or F10 (or Back+Start / L3+R3 on the gamepad) open the pause menu:
Game (resume, reset, screenshot, back to the launcher, quit), Video (internal resolution 1x-8x,
MSAA, 16:9 widescreen, clean widescreen edges, hide back faces, fullscreen, Vulkan or DirectX 11 graphics, automatic quality), Controls (gamepad,
key stick speed, invert up/down) and System (country, free play, language, launcher at start).
Graphics: applies on restart; if one cannot start the other is used (DirectX 11 often runs better on
older Intel graphics). Automatic quality: in the first game it measures the speed and, if it runs slow,
turns MSAA off and lowers the internal resolution (2x, then 1x).
Gamepad: d-pad/stick to move, A accept, B back, LB/RB change tab. F9 opens the key bindings window.

Default keys
------------
  5 coin   1 start
  Arrows  stick      Z shot      X missile (lock-on)      C bomb      A / S view change
  F2 test (enters the service menu and confirms)   F1 service (moves the cursor)
  P pause   Esc / F10 MENU   F9 keys   F11 fullscreen   F12 screenshot
  F5 save state   F8 load state   F6 slow motion (100/50/25/10 %)   F7 when paused: one frame
Mouse (Controls > Mouse aiming): the position moves the stick, left shot, right missile, middle bomb.
XInput gamepad: left stick or d-pad = stick, A/RT shot, X/B/LT missile, Y bomb,
  LB/RB view change, Start start, Back coin, Back+Start menu, Back+RB screenshot,
  Back+LB slow motion, Back+X save state, Back+Y load state.
States: 'estados' folder, 4 slots (chosen in the menu). They work with this version, on Windows and Linux.

If you are updating from an earlier version, run BUILD_GAME.bat again: the list of code to
recompile now includes the enemies' code.

First release: some graphics faults remain. Detailed status in docs/STATUS.es.md of the repository.
