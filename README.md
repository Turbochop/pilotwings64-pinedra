# Pilotwings 64 for Pinedra GPU

An unofficial native ARM port for the MiSTer FPGA. Pinedra GPU renders the game's display lists at
1024 x 768 at 4:3 by default. This build uses the US cartridge, a 60 Hz update and stereo audio.

## Changes in 0.1.4

- **Controller** defaults to MiSTer. MiSTerkun follows recorded inputs in demos,
  blinks, looks around and occasionally flicks an ear. All seven Control pages show the
  standard layout. Mission prompts use the matching buttons, and the right-stick caps
  follow the music. Choose N64 for the original graphics and text.
- **Analogue camera** works in Normal and Enhanced. Tilt the right stick up or down
  for proportional zoom on the mission and replay maps. Recorded demos keep their
  original inputs. Neither setting changes button bindings.
- The 60 fps flight loop can catch up after a slow frame. Vertex reuse, indexed batches
  and tighter bounds on transparent shuttle smoke reduce rendering work. Smoke buildup
  and dissipation use an estimated 20 Hz reference across update rates.
  Heavy scenes can still miss frames, especially at 720p with MSAA.
- Demos that finish by landing or crashing now fade before returning to the menu.
  The game still uses the same extracted data and 520-byte save.

## Changes in 0.1.3

The Hang Glider, Rocket Belt, Gyrocopter and Birdman use the game's shadow
volumes where the original selects them. The renderer uses the stencil buffer
to darken the visible surface beneath the aircraft, including floating landing pads.

Fades through menus, demonstrations and medal presentations keep the display
buffer layout stable. Photo pages now build up in a separate image. If the
driver cannot allocate that image, the game falls back to preserving the
window during that album visit. Existing saves and extracted data still work.

### Checking the installed shadow fix

Collection **20261231** shipped Pilotwings 0.1.2. **20261231b** first selected 0.1.3.
After Update All, open Pinedra Collection with **Settings → General → Check for updates**
enabled. Let the Pilotwings download finish in the menu before launching the game.
The MiSTer shortcut can still run the previous executable until that download finishes.

In Rocket Belt Class A, Test 2, look for a small dark patch under the pilot's boots
on the red and white floating pad. A Gyrocopter shadow can also cross a missile target
when the game selects its angled shadow volume. See the [shadow checks](tests/README.md#aircraft-shadows)
for the model choices and a way to verify the installed executable.

## Collection display settings

With the matching Collection update, open **Pilotwings 64 > Settings**. Choose
**Graphics** and **Frame rate** before launching the game. All modes use the same cartridge and save.
Collection starts in Normal unless you have saved an Enhanced preset.

| Graphics | Aspect ratio | Internal size | Model detail | MSAA |
| --- | --- | --- | --- | --- |
| Normal (Collection default) | 4:3 | 640 x 480 | Original | On |
| Enhanced | 4:3 | 1024 x 768 | Extended | Off |
| Enhanced | 16:9 | 1280 x 720 | Extended | Off |

Both presets start at 60 fps with mipmaps and analogue camera enabled. Frame rate is
shared across presets. At 60 fps, if drawing a flight scene runs late, the game can
skip drawing an intermediate image to keep the controls and flight clock on time.
At 30 fps the simulation still runs at 60 Hz and advances twice per full flight image. Incremental menus, photos and transitions can present more frequently.

Select **Show advanced** in Enhanced to change resolution, level of detail, mipmaps,
or MSAA. Back closes the tab. Changes are saved as you go. **Restore defaults**
resets those four graphics options. Normal ignores the saved Enhanced choices until you switch back.
The lower resolution is 640 x 480 in either aspect ratio. At 16:9 the launcher requests HDMI
fill for this game only. The 480 x 480 central UI becomes 4:3 on a wide display. Analogue
output shares the same frame and looks horizontally squeezed in this mode.

Render size leaves the MiSTer scan settings alone. On a 15 kHz CRT use Collection's 480i
scan setting. The standard Collection shortcut inherits the selected video sync source.
For CRT play select analogue sync in Collection. Independent shortcuts in cores.d bypass it.

## Standalone launch options

Set these environment variables before running `./pilotwings64 pilotwings64.dat play`.
Collection supplies explicit values through its Pilotwings display script.
The standalone program defaults to 1024 x 768 in 4:3 without those variables.

| Variable | Choices |
| --- | --- |
| `PW64_ASPECT` | `4:3`, `16:9` for native 720p, or `anamorphic` for wide 640 x 480 |
| `PW64_4X3_HEIGHT` | `768` or `480` for 4:3 |
| `PW64_RENDER_HZ` | `60` or `30` in any mode |
| `PW64_LOD` | `100` for original thresholds or `125` for 25 percent farther transitions |
| `PW64_MSAA` | `1` or `0`. Defaults to on at 480 and off at high resolutions |
| `PW64_MIPMAPS` | `1` or `0` for world texture mipmaps |
| `PW64_ANALOG_CAMERA` | `1` for smooth camera movement or `0` for the C-button camera |
| `PW64_KUN_N64` | Leave unset for MiSTer or set to `1` for N64 artwork and text |

The high-resolution 60 fps modes use bilinear filtering within the nearest mip level.
Other modes use trilinear filtering on mipmapped textures. Extended detail changes
intermediate model thresholds. Outer visibility limits, terrain, collision and the flight
simulation stay the same.

Starting with 0.1.2, textures that repeat or mirror horizontally and clamp vertically
can retain their original rows when uploaded. For power-of-two widths, the game fills
the extra rows with the bottom edge and scales the vertical coordinates. This avoids a
resize before filtering on the standard Pinedra core. Mipmap selection is unchanged.

Menu selections respond to a lighter stick movement. Return the stick toward center
before moving again. Flight controls and recorded demo inputs keep their original
thresholds. On Start and Retry, the outgoing music fades under the selection sound
and stays silent through the black transition.

Widescreen expands the camera and visibility checks horizontally by one third. The vertical view,
near and far distances, centered sights and photo framing stay the same. Left and right
instruments move out with their labels. Menus and artwork keep their proportions.
The static sky behind pilot selection is cropped vertically to fill the wider background.

## MiSTer OSD input

Set `log_file_entry=1` for the launcher's core name in the active MiSTer.ini to
enable the OSD visibility marker. The standard Collection shortcut uses this entry.

~~~ini
[p_Pilotwings 64]
log_file_entry=1
~~~

While the OSD is open the port sends neutral controller data to the game, drains
queued events and leaves the menu in control. Center the sticks and release any
held buttons to resume control. The simulation continues while the OSD is open.

## Playing

For Pinedra Collection, place your own uncompressed US cartridge dump in
`/media/fat/pinedra/install/`, select **Pilotwings 64** and install. Collection moves the dump into
its own game directory, downloads the pinned ARM release, verifies it and runs the extractor locally.
A .z64, .v64 or .n64 file of 8 MiB is supported. Keep a backup. The normalized SHA-256 is
`32e3056e854bda2e1d79ce5d050548ffcdef51003aacb0a0fd0328c70eff31b2`.

The default game directory is `/media/fat/games/pinedra/pilotwings64/`. It holds the original dump
as `pilotwings64.rom`, the extracted `pilotwings64.dat` and the 520-byte save `pilot-full.eep`.
The ARM program requires the extracted data. The help screens use the player's own captions and background.
The archive includes custom controller artwork and carries no cartridge dump, game artwork,
sound, levels or save. The original game code is translated into the ARM executable.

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

## Fidelity and validation

See the [test instructions](tests/README.md) for the instrumented build and comparison fixtures.
The Japanese release is supported by the regional audit only. The runtime uses US data.

## Local validation

With your cartridge in a separate test folder named pilotwings64.rom, run
`python3 prepare.py TEST_FOLDER`. On a MiSTer with the Pinedra libraries on LD_LIBRARY_PATH, run
`./pilotwings64 TEST_FOLDER/pilotwings64.dat 1200 gate` for seven controller checks. Other headless
arguments include `2150 controls`, `2350 lark`, `1250 views` and `6500 goose`.
The interactive argument is `play` and uses the current directory for saves.

Credits to Garrett Smith and the pw64 contributors for the matching project, and to the Pinedra GPU
and Collection contributors. The upstream MIT terms are in LICENSE-pw64.txt. Game rights remain
with their owners. No rights to game data are conveyed.
