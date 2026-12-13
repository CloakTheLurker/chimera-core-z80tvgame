# Z80 TV Game core for Chimera - scope

The Z80 TV Game is a homebrew 8-bit console designed and built from
scratch by Mr. Isizu in Japan in 1987. A Z80 at 4 MHz runs from a
32 KB cartridge ROM; the picture is 1-bit black and white made by
discrete logic (counters, buffers and a sync EPROM - there is no
dedicated graphics chip), and sound is a 1-bit speaker output. The
video circuit runs from its own RC clock, free-running against the
CPU: it sends no interrupt the CPU can see. About 37 games exist -
6 by Mr. Isizu in Z80 assembly, 22 by Inufuto through his Cate
compiler, 8 by RobertK, and one by Alex J. Lowry, who also designed
the PCBs that make the machine buildable today (19 ICs) and a
two-player successor, the Z80 TV Game 2.

This scope wraps that machine as a Chimera core, modelled on
chimera-core-minima68: a new machine written for this repository
around a vendored Z80, one `waterbox/cinterface.cpp`, native and
guest builds from the same sources, a run-native/run-wbx gate
harness, and a package built with
`waterbox/build-package.sh -r <chimera-csx checkout>`.

There is no separable upstream emulator core to wrap, the way
Minima68's `core/` or libgambatte wrap. The two existing emulators
are references, read for how the machine behaves and not copied:

- eZ80TVGAME by Takeda Toshiya (Common Source Code Project, GPL):
  a Win32 emulator whose `vm/z80tvgame` is frame-coupled generic
  CSP devices (EVENT, Z80, I8255 or Z80PIO compiled in, PCM1BIT)
  around a memory/joystick pair. Useful as an oracle for the
  picture crop and the I/O chips; its EVENT clock is in emu time,
  not integer machine cycles, so it cannot be the shipped core.
- MAME's `tvgame` driver (BSD-3): 8255 only, a nominal 50 Hz
  screen of 216x213 starting at VRAM offset 241. Its start is
  close to Isizu's own $F4, but it shows the blanking bytes and
  gets the frame rate wrong. Reference only.

Owner's decisions for this scope (2026-12-13): both machines in one
package (Z80 TV Game and Z80 TV Game 2), both I/O chips for the
original machine (8255 and Z80PIO selectable), and a fresh machine
implementation reusing the Z80 already vendored in
chimera-core-zxpoly.

## The machines

Memory map (the CAD/2000s map every emulator, Cate and z88dk
target - Lowry's PCB is built to it):

- $0000-$7FFF: cartridge ROM, 32 KB. Files are raw ROM images
  loaded at $0000 (Cate's link output is `.rom`); a short file is
  padded with $FF, as CSP pads its ROM buffer.
- $8000-$BFFF: system RAM, 16 KB.
- $C000-$DFFF: video RAM, 8 KB (see the mirror note below).
- $E000-$FFFF: not used. Reads return $FF, writes are ignored
  (CSP's dummy banks). No known software touches this range.

The Z80 runs at 4,000,000 cycles a second. Its /INT and /NMI pins
have nothing driving them on the board (the I/O chips' interrupt
outputs are not wired to the CPU), programs start with interrupts
off, and nothing in known software enables them to any effect.
The core never asserts an interrupt line.

### Video

The picture is a 1-bit bitmap in video RAM: 30 bytes per scanline,
bit 0 of each byte is its leftmost pixel (the 74LS151 mux on the
schematic selects VRAM bit 0 for the first pixel of each byte -
LSB first in hardware, and CSP, MAME and z88dk agree).

Verified 2026-12-13 from the KiCad schematic (Lowry R1) and the
sync EPROM (the 4 KB `Video ROM.bin`, SHA1 matching MAME's dump):
the raster counters are one free-running 16-bit counter clocked
by PIX_CLK (bits 0-2 = PIX_BYTE_0-2, then B0..B12; the counter
reset pins are all grounded). During video fetch the VRAM address
is counter bits 3-15, so a VRAM byte is fetched for 8 pixel
clocks in counter order. The EPROM is addressed by counter bits
4-15 and only its D0 output (SYNC) is wired up on Lowry's board;
D0 is high for 32 pixel clocks every 240 - one sync pulse per
240-pixel line, 251 short pulses per EPROM pass, plus one long
run of 318 EPROM steps (5,088 pixel clocks) as the vertical sync.
There is no blanking gate: PIX_ENABLE (through an R5/C3 delay)
only blanks the mux while the CPU accesses VRAM. So the hardware
defines fetched lines and sync intervals, and every source's
"visible window" is a crop of that one raster:

- Isizu's own constants (TVADR.ASM in his released sources):
  176x220 dots, screen address function base VRAMAD+$F4 ($C0F4).
- CSP (eZ80TVGAME) and z88dk: 176x210 from $C040 (z88dk's
  `DISPLAY` is $C03C+4, stride 30).
- Lowry's documentation and his own programs: 168x210 at $C1E4,
  which he notes can be shifted to match a TV's offset.
- Cate's renderer: picture at GRam $C16D (or $C25D in four
  games), 160x200 inside whichever window.

Simulating counter + EPROM (byte at VRAM offset O fetches at
counter pixel 8*O; TV line = sync pulse count from the first
pulse after the long run; TV column = pixels since that pulse):
every toolchain's window maps to a clean rectangle at TV columns
64-239 (after the 32-pixel sync and 32 pixels of front porch).
Vertically they sit at lines 18-237 (Isizu), 12-221 (CSP/z88dk),
26-235 (Lowry) and about 22-231 (Cate). The V-sync region hides
VRAM offsets $1C3A-$1EB5, which no toolchain's picture reaches.

V1 therefore renders the union of the toolchains' pictures:
176x226 from $C040, stride 30, LSB first (TV lines 12-237,
columns 64-239). No game's picture is cut, at the cost of a few
blank lines at the edges. Display aspect keeps CSP's pixel
aspect (window aspect 280 over 176x210): 140:113 over the
176x226 picture.

There is no beam/CPU synchronisation to model. The video clock is
a 74LS122 wired as an oscillator (Q fed back to A1) with
Rext = RV1 + R11 (a 20K trim pot in series with 10K) and
Cext = 27pF: pulse width about 0.32*R*C, so 86 ns at the pot's
minimum to 259 ns at its maximum, and a lockable NTSC-ish rate
(about 3.9 MHz, 65,536 clocks a frame) sits near the pot's top
end. The rate is a trim-to-TV adjustment anyway, and no signal
reaches the CPU, so software cannot observe the beam position. On the schematic, a CPU access
to video RAM takes over the VRAM address bus and disables the
video output for that access: on hardware a write during its
byte's fetch can tear that byte for that frame. The core renders
the picture from video RAM at the frame's end instead (the
minima68 named exception: the picture is taken at the frame's
end). VRAM contents - everything software can observe - are the
same either way.

A frame is 1/60 second of machine time, as CSP has it: frame n
runs `floor((n+1)*4000000/60) - floor(n*4000000/60)` cycles
(66666/66667 pattern; the frame counter is guest memory). The CPU
core steps one instruction at a time and reports its T-states, so
a frame runs instructions while the absolute cycle count is below
the frame's end; an instruction that crosses the boundary
finishes inside the ending frame. The picture is made after the
frame's last instruction. (On hardware the frame is whatever the
RC pixel clock and the EPROM pass make of it - about 274 lines
by the sync count above, trimmed by a pot - and no software can
observe the difference, since nothing reaches the CPU.)

### Video RAM reads and the mirror

On the board there is one 32 KB SRAM for system RAM. A CPU write
to $C000-$DFFF goes to the separate 8 KB video RAM chip and is
simultaneously written to the SRAM at the mirror address, with
video-RAM output disabled; the schematic notes that the CPU
therefore cannot read video RAM "directly" but can read its
mirror. Reads of $C000-$DFFF return the mirrored byte - the last
byte written there. That is exactly what a plain readable VRAM
array does, and it is what CSP and MAME model, so v1 models one
8 KB array at $C000-$DFFF, readable and writable. The only
observable difference from hardware is the $E000-$FFFF range
above (on hardware those addresses reach the unused tail of the
SRAM and return whatever power-on garbage is there; a survey of
all released sources found no access there, and garbage would
not be deterministic anyway).

Readable VRAM is load-bearing, not incidental: Isizu made board
variants without the mirror (his TVADR.ASM comments one with
RAM and VRAM addresses swapped), and Scramble Attacker probes
for it at startup - it writes a pattern to VRAM, reads it back,
and sets a flag (VRAMF) that switches its collision code between
reading VRAM bytes (`AND (HL)`) and a shadow-only path. On this
core the probe passes and the game reads VRAM. Verified in his
released ASM sources (TV.ASM / TVSUB.ASM), all built to the
$8000/$C000 map above; his 8255 and PIO binaries per game differ
only at the I/O init site (checked by binary diff).

### I/O ports and the two chips

The board decodes only the two low port address bits, so the
four ports alias every four addresses (MAME's `global_mask(3)`):
the core dispatches on `port & 3`.

Common to all variants:

- Port $00: player 1 controller, bits 0-5 active low (up, down,
  left, right, trigger 1, trigger 2). Bits 6-7 read 1 (pull-ups
  on the connector; CSP drives the port with $3F masked by the
  buttons). The controller is a two-button Master System pad;
  Chimera buttons: Up, Down, Left, Right, Fire, Start.
- Port $02: speaker, bit 0 (through a divider/mixer on the board;
  the extra input pin for a cartridge sound source is not
  modelled in v1). Port $02 also reads back: Isizu's sound
  routines in TVSUB.ASM do `IN A,(002H)` then RES/SET bit 0 to
  toggle the speaker, so on the original machine the latch must
  read back (8255 PC latch, PIO B data latch). On the TV Game 2
  the same read floats: its speaker latch (a 74LS375, U20) has
  no buffer back to the data bus, the data lines are pulled up
  (RN1/RN2), so port $02 reads $FF there - verified from the
  TVG2 KiCad schematic 2026-12-13. The RES/SET toggle produces
  the same bit 0 either way, so no software can tell.

Original Z80 TV Game with Intel 8255 (port $03 is the 8255
control register; port $01 is port B, unused except that its
output latch reads back):

- Port $00 = PA, input. Port $01 = PB, output latch (readable).
  Port $02 = PC, output; PC0 is the speaker. Port $03 = control.
- The init values in the wild are $9A (Cate, z88dk, Lowry) and
  $90 (Isizu's own games). Both decode as mode 0 both groups,
  PA input, PB output, PC upper and lower output, so the core
  decodes the direction bits from the control word rather than
  matching one constant.

Original Z80 TV Game with Zilog Z80PIO (port $00 = A data,
$01 = A control, $02 = B data, $03 = B control):

- Port A input mode ($4F to the control port), port B output
  mode ($0F). Port $00 reads the controller, port $02 bit 0 is
  the speaker. The PIO's interrupt output is not wired up.

Games that support both chips begin with the same startup
probe (Cate's, z88dk's and Lowry's startups): write $90 to
port $03, write $AA to port $01, read port $01 back. An 8255
returns $AA (the PB latch); a PIO returns something else (its
control/status port), and the program then sets the PIO up
instead. A second $55/$55 test separates the two. Both chips
must be modelled well enough that this probe takes the right
branch on each, because it is the first code every such game
runs. Isizu's own games do not probe: he ships each game in an
8255 build and a PIO build differing only in the init sequence
($4F->$01, $0F->$03 for the PIO; $90->$03 for the 8255), which
the core's ioChip setting selects between.

Z80 TV Game 2 (74LS logic, no programmable I/O chip):

- Port $00 = player 1, port $01 = player 2 (same bit layout,
  bits 6-7 read 1), port $02 = speaker bit 0. Port $03 has no
  device: writes ignored, reads return $FF.
- The common startup probe is harmless here by design (Lowry):
  the $AA written to port $01 is ignored (it is an input), the
  read-back has bits 6-7 set so it can never equal $AA or $55,
  and the PIO-setup writes land nowhere.

Minimal chip models for v1 (the point is observable behaviour,
not a full chip emulation):

- 8255: mode-set decode (bit 7), PA/PB/PC direction bits from
  the control word; PA reads the controller when an input,
  PB and PC read back their output latches, writes to input
  ports are stored but not driven.
- Z80PIO: control writes with low nibble $F set the mode from
  bits 7-6 ($4F = A input, $0F = B output; interrupt enable is
  bit 7 of the $x3/$x7 control words - $4F has it clear, and
  the INT line is unwired regardless); other control writes
  (interrupt vectors) are stored and ignored. A-data reads
  follow the direction mask (input bits from the pad, output
  bits from the latch), B-data bit 0 is the speaker with latch
  readback, and a control-port read returns the mode composite
  (CSP's rule: port A mode | port B mode >> 4), which is not
  $AA/$55 at probe time, as the probe requires.

Surveyed 2026-12-13 across every released source in Lowry's ROM
set - Isizu's 6 games + TVSUB.ASM, Lowry's ASM (2048, tests,
includes), Inufuto's 19 Cate games' ASM libraries, and RobertK's
8 z88dk games (no direct port I/O in his C; all through the
z88dk target library, whose joystick code already reads port 1
for the TV Game 2). The complete list of port operations in
all of them: reads of port $00 (pad), port $01 (the probe only;
pad 2 on the TV Game 2), port $02 (Isizu's sound toggle);
writes of $90/$9A to $03, $AA/$55 to $01 (probe), $4F to $01
and $0F to $03 (PIO init), and speaker bits to $02. No other
control values, no IN/OUT (C) forms, no reads of $E000-$FFFF.
The minimal models above cover all of it. Interrupts: Cate's
VVramA wraps a copy in DI/EI; with no interrupt source wired,
EI is inert. HALT appears only at the end of Lowry's display
test programs (StepOnce spends 4 T-states a halt cycle, so the
frame still advances).

Both chips are the original machine. The package declares them
as one machine, "Z80 TV Game", with an `ioChip` enum setting
(8255 default, Z80PIO) shown only for that machine - the
gambatte `linkModel` pattern (`when`). The TV Game 2 is a second
machine in the same package, system name distinct, 12 buttons
(two pads). A movie records the setting like every setting.

### Input and lag

The wrapper writes the pressed buttons into guest memory (one
byte a player, active low as the hardware reads them) before
each frame, and the port-read handler returns it. Lag reporting:
a read of port $00 (and, on the TV Game 2, of port $01) is the
input poll - the frame is not a lag frame. Port $01 reads on
the 8255 machine are the PB latch, not a pad, and do not count.
Games poll the pad in their main loop with no frame sync, so lag
frames are routine; that is the machine, not a defect.

### Sound

Port $02 bit 0 is a 1-bit level. Games toggle it for tones and
for sampled sound (Lowry's 2048 uses BeepFX digitised speech), so
the level is sampled by time, not held per frame. The vendored
Z80's port handler is called with the cycle within the
instruction (`IoWrite(port, v, tact)`), which timestamps each
change. Output is 32,768 Hz stereo integer arithmetic like the
other cores: a sample's value is the share of its cycle window
the level was high, accumulated with exact integers
(4,000,000 / 32,768 cycles a sample, remainder carried in guest
memory), duplicated to both channels, scaled to full range.
CSP's PCM1BIT at 8,000 Hz and MAME's analog speaker are both
noted as references only; 32,768 Hz is the house rate of the
other cores and keeps native and guest bit-identical.

## The CPU

The Z80 is vendored from chimera-core-zxpoly's `cpu/` - the
QuickerSpeccyP fork of UnrealSpeccyP's Z80 at commit 29df5a9,
GPL-3.0-or-later, the same pin zxpoly carries. It steps one
instruction per call (`StepOnce`), times every memory and port
cycle, and carries the hooks the machine needs (`eHandlerMemory`
for fetches/reads/writes with cycle counts, `eDevices` for port
reads/writes with `tact`, a no-op ULA for the contention hook).
The vendoring keeps zxpoly's rules: `cpu/LOCAL_CHANGES.md` records
any hook added here, and the CPU suites (ZEXALL, ZEXDOC, the Fuse
instruction corpora committed in zxpoly's `cpu/tests/data`) must
print the same numbers as zxpoly's recorded `cpu/tests/results/`
afterwards. A change that lowers a number is a red test.

zxpoly's board glue (`core/device_layer.cpp`, `core/cpu.cpp`) is
the pattern for our own: our `eMemory` is the flat map above, our
port device is the two chip models and the TV Game 2 logic, reset
holds the CPU's registers but keeps the port handler attached.
HALT spends its 4 T-states per halt cycle through StepOnce, so
a halted CPU cannot stall a frame; no known software HALTs
waiting for an interrupt that never comes, and if one did, the
frame-counted stepping still advances it deterministically.

Interrupt lines are never asserted; `INTERRUPTS` off is the
power-on state the Z80 reset leaves, matching the hardware.

## The wrapper (waterbox/cinterface.cpp)

One C++ file on the minima68 skeleton, native and guest builds
from the same sources. State that is the machine lives in guest
memory: ROM array, system RAM, video RAM, CPU registers (the
vendored Z80 object), chip latches and direction bits, speaker
level, joypad bytes, frame and audio-resample counters. The
picture buffer, the input-poll flag and (phase 2) the trace
buffer and watch table are ECL_INVISIBLE, so no savestate holds
them and a Turbo seek stores the same bytes drawn or not - the
check every core now runs.

Frame run: write this frame's buttons into the joypad bytes;
run StepOnce until the absolute cycle count reaches this frame's
end (`floor((n+1)*4000000/60)`); each port write timestamps the
speaker into the audio accumulator; render the picture from
video RAM; emit this frame's audio samples.

Loading: one ROM file slot, copied to the ROM array; a file over
32,768 bytes is refused with the reason named (multicarts and
the experimental bank-switched cartridge are out of v1 - see
below). System and video RAM start zeroed (CSP zeroes its RAM on
reset; hardware is garbage, and games clear what they use - the
Cate and z88dk startups clear $8000-$DFFF explicitly).

`waterbox.config` declaration: machines Z80TVG and Z80TVG2,
extensions `.rom` and `.bin` (Cate links `.rom`; `.bin` is what
Lowry's downloads mostly are) both suggesting Z80TVG, video
176x226 from $C040 at 60/1 with display aspect 140:113 (see
Video), audio 32,768 Hz with capacity 1024 samples a frame (a
60 Hz frame at 4 MHz makes about 547 samples), deterministic, no
firmware. Controls:
Up/Down/Left/Right/Fire/Start on Z80TVG; the same twice (P2
prefixed) on Z80TVG2. Buttons live in two places that must agree
(cinterface tables and the config), checked by the gate.

## Savestate shape

miniBox saves guest memory, so a state is: ROM array (immutable,
but in memory like every other core's loaded program), system
RAM, video RAM, CPU registers including R, I, IM and the
alternate set, chip control/latch state, speaker level, joypad
bytes, frame counter and audio remainder. Two things to prove in
the gate: a save/load between StepOnce calls continues
identically (the CPU keeps no hidden state outside its object -
zxpoly's board already proves this shape), and a state stored
after a frame run with rendering off is byte-identical to the
same frame drawn.

## Tests (gambatte/minima68 rules: own test inputs, broken first)

- `tests/make-testprog.py` writes one Z80 program, machine code
  assembled in the script, that runs on all three variants
  through the startup probe: it records which chip it detected,
  clears RAM, draws a pattern touching the first and last bytes
  of the rendered window, writes a pattern to VRAM and reads it
  back (the VRAMF probe games do), toggles the speaker both by
  OUT (02h) and by an IN (02h) read-modify-write, echoes both
  joypad ports into system RAM and a VRAM row, and counts
  main-loop iterations into system RAM. No game ROM is
  committed.
- Gate (run-native vs run-wbx): N frames -> identical BGRA
  picture hash, audio sample sequence and RAM/VRAM dumps in both
  builds; savestate round-trip continues identically; the
  testprog boots to its expected picture and detected-chip byte
  under ioChip=8255, ioChip=Z80PIO and on Z80TVG2 (P2 port reads
  work there and read back the PB latch on the 8255 machine);
  lag frames count 0 when the program polls port $00 and all
  frames when a variant never polls; an over-size ROM is refused.
- `upstream:z80tests`: the vendored CPU's suites through this
  repo's copy, judged against zxpoly's recorded results.
- Frontend test in real Chimera: project with the test program,
  run frames, save/load, advance; `engine:turbo-states` check.
- Games of yours (`tests/games-local/`, ignored by git): Lowry's
  ROM set and Cate-built ROMs run 2,000 frames through both
  runners to the same hash. A skip is not a pass.
- Break the test on purpose once per leg (swapped joypad bits,
  wrong crop offset, speaker inverted) and see the gate fail
  before trusting it.

## Explicitly out of v1

- Multicarts (the 16-in-1 DIP-switch cartridge) and the
  experimental 256 KB bank-switched cartridge (two 16 KB page
  registers; Lowry's PCB is untested). ROMs over 32 KB are
  refused by name.
- The cartridge's extra sound-source pin and the AUDIO_DIV
  mixing divider: the speaker is the game's bit 0 only.
- A beam-timed picture (VRAM writes tearing at the fetch
  instant): unobservable to software, see Video above.
- Isizu's original 1980s hand-drawn schematic, which Lowry notes
  has a different memory map from the CAD map above. v1 targets
  the map all emulators and toolchains use.
- Trace, registers panel and memory watches: phase 2, on the
  vendored CPU's existing fetch/read/write hooks (the pattern
  zxpoly's `core/debug.cpp` and minima68's trace both follow),
  after the gate passes without them.
- Publishing, the roster row in Chimera: the owner's.

## Verifications done (2026-12-13, before the build)

Against Lowry's R1 KiCad schematic (parsed netlist), the sync
EPROM dump, and every released source in his ROM set (Isizu's
ASM, Lowry's ASM, Inufuto's 19 Cate games, RobertK's z88dk
sources):

1. Picture: no hardware blanking window exists (see Video).
   The counter/EPROM simulation gives the exact VRAM-to-TV
   mapping; all toolchain windows are crops of it, with TV
   columns 64-239 and line ranges as listed. V1 renders the
   union, 176x226 from $C040.
2. PIO sufficiency: the complete port-operation list over all
   sources is the probe, $4F/$0F PIO init, $90/$9A 8255 init,
   pad reads on $00 (and $01 on the TV Game 2), speaker writes
   and Isizu's port-$02 readback toggle. The minimal chip
   models cover all of it; details under I/O above.
3. VRAM reads: yes - Scramble Attacker probes readability and
   reads VRAM for collision; the readable-mirror model is
   required. No source accesses $E000-$FFFF.
4. Isizu's games are built to the CAD map ($8000 RAM, $C000
   VRAM, ORG $0000; TVADR.ASM). His 8255/PIO binary pairs
   differ only at the init site (binary diff).

5. TV Game 2 port $02 reads: the 74LS375 speaker latch has no
   buffer back to the bus and D0-D7 are pulled up (RN1/RN2 in
   the TVG2 KiCad schematic), so reads return $FF there.
   Isizu's RES/SET toggle is unaffected (see I/O above).
6. Cate's first GRam byte is exactly the equate, $C16D (or
   $C25D in four games, 240 bytes = 8 lines lower): tracing
   PresentVram's exx register flow, the first pattern byte is
   written at HL' = GRam on the first changed cell, and the
   picture lands at TV lines 22-221 (or 30-229), inside the
   union window either way.
7. PIX_CLK: Rext = RV1 (20K pot) + R11 (10K), Cext = 27pF,
   pulse width ~0.32*R*C = 86-259 ns over the pot's travel;
   a 60 Hz frame (65,536 clocks) needs ~255 ns, near maximum.
   It is a trim, unobservable to software; the core's frame is
   defined in CPU cycles regardless.

No open questions remain from the scoping pass.

## Effort estimate

Repo skeleton on the minima68 template (meson native/guest,
scripts, gate harness): half a day to a day, most of it vendoring
the zxpoly CPU tree cleanly. Machine and wrapper (memory map,
8255 and PIO minimal models, TV Game 2 ports, speaker sampling,
picture, frame loop): two to three days. Test program and gate,
frontend run, games-local pass: one to two days. Total roughly
four to five and a half focused days (the crop and I/O-chip
verifications above are done), plus phase 2 trace/watches (one
to two days) after the gate passes. The CSP wrap remains the fallback if the vendored
CPU's glue proves heavier than expected - it is kept in the
scope, not discarded, but its clock model makes it the worse
TAS core on paper.
