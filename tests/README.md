# Reproducing the fidelity audit

Run in a private working directory. Keep the two matched US checkouts, Japanese input, archives, unpacked assets, RAM snapshots and logs outside tracked source. The diagnostics write only to local/, a scratch working directory or /tmp on the target. Use a fresh directory for each save fixture.

## Host

Use Python with the decompilation prerequisites and crunch64. These commands assume the current directory contains pw64 and pilotwings64-pinedra. Set ARM_CC, ARM_STRIP, MIPS_NM, SDK_INCLUDE, SDK_LIB and HOST_CC to the cross GCC, strip, nm, Pinedra headers, runtime libraries and a native C compiler. The original test used six build jobs, ARM Linux hard-float GCC and Windows LLVM-MinGW for the offline tests. The Japanese input is the verified raw cartridge from the player's archive. Omit that one comparison if unavailable.

~~~sh
P=pilotwings64-pinedra
python "$P/build.py" --decomp pw64 --cc "$ARM_CC" --strip "$ARM_STRIP" --nm "$MIPS_NM" --include "$SDK_INCLUDE" --libs "$SDK_LIB" -j 6
python "$P/tests/package.py" "$P/dist/pilotwings64-mister-0.1.4.tar.gz" pw64/baserom.us.z64
python "$P/tests/regions.py" pw64/baserom.us.z64 "$P/local/fidelity/jp.z64"
HOST_CC="$HOST_CC" python "$P/tests/music.py"
python "$P/tests/build_audit.py" --tree "$P" --cc "$ARM_CC" --include "$SDK_INCLUDE" --libs "$SDK_LIB"
~~~

For comparison, build v0.1.0 e834bc3 in an independent directory with the same toolchain and run the candidate tests/build_audit.py with --tree set to the release directory. Each instrument is local/probe in its own build tree. Use oldaudit and newaudit as their target names. The instrument disables physical input and ordinary save writes. It uses new temporary files for the explicit fixture mode only. Changes to hooks must be reviewed if a patch anchor fails.

The processor test uses the translated code directly. Inspect the release and new local/part06.c at pw_80231a10 and asm/kernel/decompress_mio0.s in the US checkout. Review unsupported counts in the generator output. Host audio metrics go to local/music/tracks.csv and local/music/unmapped.csv. The exhaustive and binary lookups both consume the supplied US bank. The event timeline is independently decoded. The logged absence of an instrument is a lookup result, not an original audio capture.

## MiSTer headless checks

Unpack the private candidate archive into a fresh temporary directory. Use the verified US data pack from prepare.py as data.dat. The catalogue UI is separate from this test. The following shell commands run on the device in that scratch directory.

~~~sh
set -eu
export LD_LIBRARY_PATH=/media/fat/pinedra/lib
sha256sum pilotwings64 data.dat
for pair in 'fx' 'pedal' 'gyroenv' '910 sweep' '1200 gate' '1250 views' '1500 look' '1500 center' '2150 controls' '2350 lark' '2350 mountain' '1700 photo' '1800 hint' '6700 retry' '6500 goose' '1550 takeoff' '1600 bird60' '1600 bird20'
do
  set -- $pair
  nice -n 12 ./pilotwings64 data.dat "$@" > "q-${2:-$1}.log" 2>&1
done
./newaudit data.dat unit
for x in oldaudit newaudit
do
  ./"$x" data.dat rings > "$x-rings.log"
  nice -n 12 ./"$x" data.dat 19500 retry > "$x-retry.log" 2>&1
  nice -n 12 ./"$x" data.dat 1450 flight > "$x-flight.log" 2>&1
  mkdir "$x-fixture"
  (cd "$x-fixture" && "../$x" ../data.dat 1200 cursor > cursor.log)
done
./newaudit data.dat 1450 flight > newaudit-repeat.log
./newaudit data.dat 940 sweep > newaudit-sweep.log
mkdir upgrade fresh copied
(cd upgrade && ../oldaudit ../data.dat 1200 writefixture && ../newaudit ../data.dat 1200 readfixture)
(cd fresh && ../newaudit ../data.dat 1200 writefixture && ../newaudit ../data.dat 1200 readfixture)
cp "$SAVE_COPY" copied/fixture.eep
(cd copied && ../newaudit ../data.dat 1200 copied)
cmp "$SAVE_COPY" copied/fixture.eep
~~~

Set SAVE_COPY to a copy of an existing initialized file with slot 1 in use. The fixture writes score 87 and one photo metadata entry, and refuses to overwrite an existing fixture file. The original script tested Scoring via a down input from Start. The current cursor fixture moves right twice then down. The last direction can leave Hint selected. Change the two X pulses to zero to repeat the Scoring case.

## Presentation and timing

Launch the instrument through the Pinedra Collection 125 MHz core with a private mapping. The test sends its own inputs and exits at 900 flight updates. Each process starts from zeroed guest state. Leave display configuration untouched. The first series ran old, new, new, old. The black-swap trial and final series each added two candidate runs.

~~~sh
export LD_LIBRARY_PATH=/media/fat/pinedra/lib PND_VSYNC=1 PND_SPLASH=0
unset PND_240P
export PW64_PROFILE_ALL=1  # Compare the same 900 images at 60 Hz.
./oldaudit data.dat play > before-1.profile 2>&1
./newaudit data.dat play > newaudit-1.profile 2>&1
./newaudit data.dat play > newaudit-2.profile 2>&1
./oldaudit data.dat play > before-2.profile 2>&1
unset PW64_PROFILE_ALL
~~~

Copy the logs to the host and use compare.py. The retained initial traces are called before-flight.log, current-flight.log and current-1.log.

~~~sh
python "$P/tests/compare.py" flight oldaudit-flight.log newaudit-flight.log newaudit-repeat.log
python "$P/tests/compare.py" profile before-1.profile before-2.profile newaudit-1.profile newaudit-2.profile
~~~

On Windows compile the GL snapshot reader with LLVM-MinGW. Run inside a private scratch folder. The existing frames.txt list has one absolute path with forward slashes per line, each naming an 8 MiB guest RAM capture. Use the four cursor snapshots as a smaller fixture. Render each version in a separate folder with the same reader. Compare the selected frame and check the pixels inside the button inset and outside the two border extents. The GL program uses the active desktop driver. It does not emulate CRT scanout.

~~~sh
"$HOST_CC" -O2 -I"$P" "$P/tests/frames.c" -o "$P/local/frames.exe" -lopengl32 -lgdi32 -luser32
"$P/local/frames.exe" . < frames.txt
~~~

The cache test returns 3 if the image is stale after changing texel data. The updated path must return 0, with zero reported GL errors and no unsupported draw commands. The original 253 private frames and hardware snapshots are not part of the repository. A matching game revision, inputs and camera are required before interpreting differences as visual defects.

## Return fades

Run the current audit executable headless with the US data. The first check
watches all six automatic demos. The second opens Hint, then View Demo, and
leaves it playing until it returns to the briefing. Both verify one uninterrupted
15-step fade per flight, including the two glider recordings that reach Results
early. The existing hint test also exercises a manual skip.

~~~sh
./newaudit data.dat 41000 demofade
./newaudit data.dat 5000 viewfade
./newaudit data.dat 1800 hint
~~~

Run the snapshot reader at both 4:3 heights and both wide settings. Its built-in
test walks all 16 state IDs. It checks the two setup clears, the short Options
panels, the 15-step fades, vehicle selection's 26-command first step and the
full Congratulations scene between results and vehicle selection. A separate
check exercises the album in briefing, pause, results and Options. It overwrites
the window between incremental updates and verifies that the stored marker
survives, the rest of the image is clean and the target is released on exit.

On MiSTer, start Options and visit Sound and Photo Album. Let the title run into
an attract demo and try Hint → View Demo. Check the pilot introduction, the
return to the title, the Cannonball tally, credits and both exits from results.
Review a photo from pause and after a flight. Look for horizontal bands or old
menu borders. Each album visit should log `Album page`. A driver that cannot
allocate the offscreen target logs `Album target unavailable` and falls back to
window preservation for that visit only.
For the medal route, earn a new medal, choose Next on the breakdown and Next
on the total, then check the fade into Congratulations and the return to vehicle
selection. A score that leaves the medal unchanged can bypass this sequence.

## Aircraft shadows

For a stock Collection install, these read-only checks distinguish the desired release,
the archive last unpacked, and the executable that will actually run.

~~~sh
cd /media/fat/pinedra/pilotwings64
cat source.txt
head -1 pinned.txt
sha256sum pilotwings64
~~~

For 0.1.4 the archive SHA-256 is `e77d9dfdbd61ed0dbf94b1b0e1f98471215dadc7e2ec9ae70c8b2bf64358003f`
and the executable SHA-256 is `0323b51dfa014ac57a99d156487ac064ee81babd0ee1d8a0b5da8fbe6aeb045c`.

For 0.1.3 the archive SHA-256 is `585700fa440cdab68878fd2509e65b9bc7c410a7cf31e2dbbbb0d2dd7b900e49`
and the executable SHA-256 is `cb8dd08cadc02e0d638db458ab0d724d1523e5bbf47358e8082c1fc4b68737cf`.
The 0.1.2 executable starts with `3f60ec9e96eb`. Later releases have their own hashes.

### Which shadows to expect

The US cartridge has four models with the two-pass shadow flag among 363 models
and 101 terrain chunks. In 0.1.2 the translator substituted the flat model for all
four at setup. In 0.1.3 the guest selects the model. The [original routine](https://github.com/n64decomp/pw64/blob/4104217140bf8d51d9d5075f97e527a69367261f/src/app/shadow.c#L180-L240)
tests terrain at a projected position. A miss selects a flat sea-level shadow even
if a floating object is between the aircraft and the water.

| Event | US model IDs in hex | Behaviour |
|---|---|---|
| Hang Glider | 112 / 111 | Angled volume or flat shadow. The cockpit camera also requests the flat model. |
| Rocket Belt | 120 / 11F | Vertical volume or flat shadow. Active floating pads can receive the pilot's shadow. |
| Gyrocopter | 129 / 128 | Angled volume or flat shadow. A billboard, disc or ball can receive the volume. |
| Birdman | 13D / 13C | Angled volume or flat shadow. |
| Jumble Hopper | 151 | Flat model aligned to the surface. |
| Sky Diving | 148 | Separate flashing formation marker with its own visibility rules. |
| Cannonball | — | No player shadow model was found in the event logic. |

The [pads](https://github.com/n64decomp/pw64/blob/4104217140bf8d51d9d5075f97e527a69367261f/src/app/hover_pads.c#L62-L75)
and [missile targets](https://github.com/n64decomp/pw64/blob/4104217140bf8d51d9d5075f97e527a69367261f/src/app/targets.c#L36-L87)
write depth. Neither object creates its own dynamic ground shadow. For the pilot's
shadow to appear, the volume has to intersect a visible surface within its reach.

### Regression checks

The snapshot reader requests an 8-bit stencil buffer. Its built-in shadow check uses two
faces and three receiver depths. Only the receiver between the faces should darken. The
test checks that scene depth survives and the mask clears before the next picture.
It runs even with empty standard input.

For the optional receiver check, use the snapshot reader built above. Give it a
nonempty list of private US flight captures where the shadow should visibly land
on an active pad or missile target. Use one forward-slash path per line.

~~~sh
PW64_4X3_HEIGHT=480 "$P/local/frames.exe" --receiver < receivers.txt
PW64_4X3_HEIGHT=768 "$P/local/frames.exe" --receiver < receivers.txt
~~~

The reader renders each capture three times. It compares scene depth with and
without the target mesh, then checks for darkening on those pixels when it restores
the shadow column. A shadow elsewhere in the picture cannot satisfy this check.
Exit 26 means the expected receiver check failed. Empty input returns 27.
Use a 0.1.2 landing as a negative control. Keep genuine sea-level fallbacks and
frames where the shadow falls outside the visible part of the pad out of the positive set.

The 0.1.3 audit passed at both resolutions on 48 captures across 16 floating pads,
eight further off-centre landing captures, and 24 selected Gyrocopter approaches.
Of 43 controlled approaches, the game chose a volume for 1 of 3 billboards, 10 of 10
discs and 13 of 30 balls. These counts depend on the heading and position. They
are not a list of permanently shadowed targets.

On ARM, run `2300 mountain` for Hawk's descent. At flight ticks 1066–1067 and 1078–1079
the shadow column must stay attached to the glider across sharp changes in ground
height. The game can still choose its flat model over water. Run `1250 bird20` and
`1250 bird60` to check the Birdman column and its heading.

## Display layout and snow

Run these in a scratch directory on the MiSTer after building the candidate instrument.
The layout test enters the snowy Gyrocopter mission with simulated controls. It verifies
the camera limits, checks the original callback and counts flakes that reach the last pixel
row and outer strips over 540 flight updates.

~~~sh
export LD_LIBRARY_PATH=/media/fat/pinedra/lib
PW64_ASPECT=4:3 ./newaudit data.dat 1450 layout
PW64_ASPECT=16:9 ./newaudit data.dat 1450 layout
~~~

The local snapshots `snow-480.ram` and `snow-720.ram` include the projected flake list
after 8 MiB of guest memory. Wide snapshots also include two 4200-byte HUD command maps
before the flakes. Use the matching PW64_ASPECT when running frames.exe. Original 8 MiB
captures can still be read in 4:3 mode and omit the extra particle data. Keep all captures
private. The desktop renders check placement and GL errors but do not measure scanout.

## OSD input capture

Compile the fixture after generating the local headers. Run it as a standalone ARM
program. It feeds synthetic events to private pipes, with a mock visibility marker
and held-button and axis queries. It never grabs the real controller.

~~~sh
"$CC" -O2 -std=gnu11 -ffunction-sections -Wl,--gc-sections -I. tests/osd.c -lm -o local/osd-test
~~~

For a live check, toggle the MiSTer menu and check that /tmp/OSD_VISIBLE changes
from 0 to 1 and back. Check the launch log for capture and return after releasing
the controls. A missing marker requires the per-core setting in the README.

## Flight cadence, screen shape and NEON

Use a local build and a separate probe. The probe writes measurements at the
end so serial output stays out of the measured flight. For the 480 comparison,
put four logs named f1.profile, a1.profile, a2.profile and f2.profile in one
folder. Run the 4:3, anamorphic, anamorphic and 4:3 legs in that order with `PW64_LOD=100`. Keep
the 720 and extended LOD traces in a second folder. Set `PW64_4X3_HEIGHT=480` for the 640 x 480 baseline. The reference contains
900 consecutive Hang Glider position samples. Compare by age in flight since
a menu sound can move the first flight frame by a few ticks.

~~~sh
python tests/aspect_profile.py local/wide/ana480/logs
python tests/flight_profile.py local/wide/lod720/logs local/wide/ana480/logs/f1.profile
"$ARM_CC" -std=gnu11 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -ffp-contract=off -fno-strict-aliasing -I. tests/unpack.c -o local/unpack-test
~~~

Run the unpack test on the ARM board after building the game locally. It compares
the scalar and NEON output byte for byte before timing six alternating passes.
Use `-DPW64_SCALAR` in a comparison build of native.c to force scalar unpacking.
The flight report measures time between completed swaps, including any waits.
It excludes the cut from the black hold to the first flight frame. The 30 fps
path must submit exactly 450 flight images and advance all 900 updates.

For a 4:3 resolution trial use the same model threshold setting on both legs.
Run 480 with the original queue settings and 768 with the 720p60 queue settings.
Check for a 1024 x 768 viewport, disabled multisampling, zero samples and the
same 900 positions as the 640 x 480 reference. Use the layout and controls
fixtures to check snow clipping and the camera sights at the new resolution.

## Flight clock

From the project root, exercise the 60 Hz scheduler without game data or a GPU.

~~~sh
cc -std=c11 -O2 -I. tests/flight_clock.c -lm -o local/flight-clock-test
./local/flight-clock-test
~~~

The test covers regular swaps, 20–42 ms render intervals, recovery, long stalls,
pause, photos and fades. The GL reader above also forces a missed draw just
before the last demo picture is faded out and checks all 15 steps.

Leave `PW64_PROFILE_ALL` unset to profile normal play. Compare the same guest
updates with `flight_profile.py`, including every position and frustum sample.
A 60 Hz run can have up to three consecutive `Omitted` entries when behind.
Measure intervals between completed swaps, including time spent on intervening
updates. Use `PW64_PROFILE_ALL=1` only in the audit executable for fixed image
comparisons with `compare.py profile`. The 30 fps schedule is unchanged.

## Fast3D geometry reuse

After generating the local guest headers, build the standalone regression test from
the port directory. It needs no cartridge data or OpenGL context at runtime.

~~~sh
"$HOST_CC" -std=gnu11 -O2 -Wall -Wextra -Werror -I. tests/geometry.c -o local/geometry-test
./local/geometry-test
~~~

The test compares vertex loads against the scalar decoder, including edits at
the same address, unaligned reads and the wrap at the end of guest RAM.
It expands the indexed batches again and checks every corner against the
original triangle stream, including partial slot reloads and a full 3,072
element batch with no shared vertices. Repeat on ARM with the game's NEON flags.

For visual regression checks, render the same captured lists with both paths
and compare the complete color and packed depth/stencil buffers on desktop.
Check both the first submission and a second submission with the cache warm.
On Pinedra, submit a warm-up frame and read color immediately after each swap.
Reading before the swap while depth or stencil is live can return an older frame.

## Smoke coverage

~~~sh
"$HOST_CC" -std=c11 -O2 -Wall -Wextra -Werror -I"$P" "$P/tests/smoke_mask.c" -lm -o "$P/local/smoke_mask"
"$P/local/smoke_mask"
~~~

The test moves one faint texel through every location in a synthetic 64 x 64
texture and checks conservative coverage in all eight orientations across
six projected sizes and positions. It also checks empty and solid textures.
Keep the left and top edges fixed so Pinedra starts interpolation at the
same position. Desktop pixel comparisons alone can miss a rounding change.

For the Class B Gyrocopter Test 1 regression, compare both renderers on
each identical list through the countdown and ascent. Warm up each surface,
read RGBA after each swap, and compare every byte. Count two triangles per
fully rejected quad. Check the original scissor again on the following draw.
Record frame times in a separate pass with no readback or duplicate draws.

## Controller pages and map zoom

Run these from the port directory after build.py, using the extracted data pack.
The page test composes every page without OpenGL, checks the pixel hashes, rejects
a damaged background and checks analogue, digital and recorded zoom input.
The second test runs the translated shuttle update with seven time steps.

~~~sh
"$HOST_CC" -std=gnu11 -O2 -I. tests/controls.c -lm -o local/controls-test
./local/controls-test "$DATA/pilotwings64.dat"
python tests/shuttle.py
~~~

Compare all seven pages with Controller set to MiSTer and N64. Inspect the moving
right-stick caps on a multi-test mission. On both maps check partial and full travel,
rotation, exit and return to flight at 30 and 60 fps. In 4:3 watch the long glider
messages for a folded right ear. The message takes priority over the idle flick.

## Custom artwork

The normal build uses Python and the two compressed custom art files in controls/.
The HUD file holds the user-designed MiSTerkun controller, stick cap, eye poses
and eight animation tracks. The panel file holds sparse transparent controller and
callout layers, animation tiles and layout coordinates. It contains no background or
caption images. The game reads those from the same verified data pack used in 0.1.3.

To edit the high-resolution design, install @napi-rs/canvas 0.1.100 in a separate
Node workspace, point NODE_PATH at its node_modules and run
`node controls/pack.cjs /path/to/baserom.us.z64`. It measures the original
caption boxes and chooses background donor coordinates from the US image.
Rebuild and inspect the seven pages before refreshing the reference hashes.
