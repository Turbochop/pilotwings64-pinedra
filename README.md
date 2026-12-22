# Pilotwings 64 for Pinedra GPU

An unofficial native ARM port for the MiSTer FPGA. Pinedra GPU renders the game's display lists at
640 × 480 interlaced. This build uses the US cartridge, a 60 Hz update and stereo audio.

## Playing

Once available in Pinedra Collection, place your own uncompressed US cartridge dump in
`/media/fat/pinedra/install/`, select **Pilotwings 64** and install. Collection moves the dump into
its own game directory, downloads the pinned ARM release, verifies it and runs the extractor locally.
A .z64, .v64 or .n64 file of 8 MiB is supported. Keep a backup. The normalized SHA-256 is
`32e3056e854bda2e1d79ce5d050548ffcdef51003aacb0a0fd0328c70eff31b2`.

The default game directory is `/media/fat/games/pinedra/pilotwings64/`. It holds the original dump
as `pilotwings64.rom`, the extracted `pilotwings64.dat` and the 520-byte save `pilot-full.eep`.
The ARM program requires the extracted data. Release archives contain no cartridge, artwork, sound,
levels or save. The original game code is translated into the ARM executable.

| N64 | Standard XInput | Keyboard |
|---|---|---|
| Stick | Left stick | Arrow keys |
| A and B | South and east | Space and Esc |
| Start | Start | Enter |
| Z and R | Left and right bumpers | Q and E |
| L | Select | Tab |
| C buttons | Right stick | W A S D |
| C up and down | West and north | X and Y |

The Pro 2 N64 mapping swaps the A and B positions. The camera supports proportional look where the
event permits. The port adjusts Hang Glider steering and Birdman lift for the higher update rate.
Replay durations approximate the original variable-rate recordings. This is an experimental port.

## Building

The upstream is [n64decomp/pw64](https://github.com/n64decomp/pw64/tree/4104217140bf8d51d9d5075f97e527a69367261f).
Follow its Linux prerequisites and activate a Python virtual environment. Install Git, make, MIPS
binutils, an ARM Linux hard-float cross compiler with sysroot and the Pinedra runtime SDK. Use the
SDK include folder with pinedra.h and SDL2, and the library folder with libGL.so.1 and libSDL2-2.0.so.0.

```sh
python3 build.py --rom /path/to/your-dump.z64 --include /path/to/include --libs /path/to/lib
```

This fetches the pinned checkout and submodules under local/, builds the US target and compares it
byte for byte with the cartridge. To use an existing matched checkout, replace `--rom FILE` with
`--decomp DIR`. Use `--cc`, `--strip` and `--nm` to select cross tools. The generator uses matching
ELF symbols and program instructions to emit C translation units. Generated files and local inputs
stay private. The package under dist/ holds the stripped ARM program, prepare.py and the upstream MIT notice.

## Local validation

With your cartridge in a separate test folder named pilotwings64.rom, run
`python3 prepare.py TEST_FOLDER`. On a MiSTer with the Pinedra libraries on LD_LIBRARY_PATH, run
`./pilotwings64 TEST_FOLDER/pilotwings64.dat 1200 gate` for seven controller checks. Other headless
arguments include `2150 controls`, `2350 lark`, `1250 views` and `6500 goose`.
The interactive argument is `play` and uses the current directory for saves.

Credits to Garrett Smith and the pw64 contributors for the matching project, and to the Pinedra GPU
and Collection contributors. The upstream MIT terms are in LICENSE-pw64.txt. Game rights remain
with their owners. No rights to game data are conveyed.
