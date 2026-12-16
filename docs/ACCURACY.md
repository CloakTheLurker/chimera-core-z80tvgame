# Accuracy of the Z80 TV Game core

This note says how faithful the core is to the machine, part by part: what
is exact, what is modelled only as far as released software can tell, what
is deliberately unmodelled, and what has not been proved. The machine facts
behind it are in docs/SCOPE.md.

Short version: high accuracy for everything software can observe on this
machine. A CPU from an established Z80 core, stepped with its T-states; the
memory map and the readable video-RAM mirror; every I/O operation any
released program uses, on both chips and the TV Game 2; the picture as the
union of the toolchains' windows over the raster the sync EPROM defines;
1-bit sound sampled from the cycle timeline. What is missing is either
invisible to software (beam tearing, the RC pixel clock's exact rate, power-on
RAM garbage, the analog audio path) or outside the chosen scope (bank-switched
cartridges, the cartridge audio input). A picture cross-check against
eZ80TVGAME's binary was completed (four programs, pixel-exact once CSP's own
2-pixel draw offset is accounted for); what was not done is comparison
against real hardware and full playthroughs.

## How the facts were established

- The R1 KiCad schematic (netlist parsed) and the 4 KB sync EPROM dump
  (SHA1 matching MAME's dump): the raster counter wiring, VRAM address
  multiplexing, sync waveform, speaker latch wiring and port-$02 readback
  behaviour of the TV Game 2.
- Every released source in Alex Lowry's ROM set: Isizu's six games and
  TVSUB.ASM, Lowry's own assembly programs and includes, Inufuto's Cate
  games' ASM libraries, and RobertK's z88dk games (none of which uses direct
  port I/O). They were read for port operations, VRAM access and memory use.
- The core's own test program (tests/make-testprog.py, Z80 code assembled in
  the script) and the gate, native and sandboxed; Chimera's headless runner
  and window test; the vendored CPU's interrupt, DAA and Fuse suites against
  zxpoly's recorded results.
- The two existing emulators (Takeda Toshiya's eZ80TVGAME / Common Source
  Code Project and lsluk's vdmgr) were read as references for behaviour and
  options. No code from them, from MAME's tvgame driver or from any other
  emulator is included.
- A picture cross-check against the released eZ80TVGAME binary
  (z80tvgame_i8255.exe, December 2026 build): the same 8255 ROM loaded into
  both, screenshots compared pixel by pixel (details under What was tested).

## CPU (Z80)

- **Core.** The Z80 vendored in cpu/ is the QuickerSpeccyP fork of
  UnrealSpeccyP's Z80 as carried by chimera-core-zxpoly at commit
  031a85d4. It times every memory and I/O cycle, carries MEMPTR, the Q
  register and the flag refinements that fork adds, and steps one
  instruction per call, reporting the T-states spent. This repository
  adds no change to it.
- **Suites.** Against the numbers zxpoly recorded for this pin, this repo's
  gate runs interrupt 10/10, DAA 2048/2048 and Fuse 1350/1356. The recorded
  full baseline for the vendored core is 8,741 passing cases and 52
  failures: ZEXALL and ZEXDOC 67/67 each, the Raxoft suites mostly passing
  (6 failures in V1_2A ccf/flags/full), the Woodmass suites 47/47 and
  58/58, daa 2048/2048, fuse 1350/1356, zx-timing 36/72 (mostly ZX
  Spectrum contended-timing cases, plus uncontended R/loop/SP counts),
  singlestep 1606/1610, singlestep-bus 1610/1610, and interrupt 10/10.
  The full run takes about eight minutes (mostly ZEXALL and ZEXDOC) and is
  not part of this repo's automatic gate; the 106 MB SingleStep corpus is
  not vendored, so the singlestep suites are not run here. Those 52
  failures are known limits of this Z80 core (contended timing, a few
  undocumented flags and block-instruction R/WZ details), inherited from
  the fork.
- **Interrupts.** The board wires the Z80's /INT and /NMI to nothing.
  The core never asserts either line, so EI/DI are inert; that matches the
  hardware. HALT spends 4 T-states per halt cycle through the stepping loop,
  so a halted CPU cannot stall a frame.
- **Limits of proof.** Only the suites above and the programs run were
  executed. Z80 instruction-level correctness is inherited from the vendored
  core and its upstream tests, not re-proved here beyond the suites listed.

## Memory map

- $0000-$7FFF: 32 KB cartridge ROM, read only. A short file is padded with
  $FF, as CSP pads its ROM. Files over 32 KB are refused by name.
- $8000-$BFFF: 16 KB system RAM, readable and writable.
- $C000-$DFFF: 8 KB video RAM, readable and writable. On hardware the 8 KB
  VRAM chip is written together with a mirror in the system SRAM, and reads
  return the mirrored byte; a plain readable VRAM array is the same thing
  as far as software can observe, and is what CSP and MAME model. This
  matters: Isizu made variants without the mirror, and Scramble Attacker
  probes VRAM readability at startup and switches its collision code on the
  result. The probe passes here and the game reads VRAM.
- $E000-$FFFF: reads $FF and takes no writes. On hardware these addresses
  reach the unused tail of the SRAM and return power-on garbage. No released
  source touches the range, and garbage would not be deterministic anyway.
- **Reset state.** RAM and VRAM start zeroed, as CSP zeroes its RAM; hardware
  powers up with garbage. The Cate and z88dk startups clear $8000-$DFFF
  themselves.
- **Not supported.** Multicarts (the 16-in-1 DIP-switch cartridge) and the
  experimental 256 KB bank-switched cartridge: any file over 32 KB is
  refused. No bank registers exist on the plain 32 KB map.

## I/O ports and the chips

The board decodes only the two low port bits, so the four ports alias every
four addresses; the core dispatches on port & 3.

Operations actually used by released programs, from the source survey: reads
of port $00 (the pad), port $01 (the startup probe, and player 2 on the TV
Game 2), port $02 (Isizu's read-modify-write sound toggle); writes of
$90/$9A to $03 and $AA/$55 to $01 (the probe), $4F to $01 and $0F to $03
(PIO setup), and speaker bits to $02. There are no IN/OUT (C) forms and no
reads of $E000-$FFFF in any surveyed source. The models below cover all of
it and were checked by the gate's chip legs.

### Original machine, Intel 8255 (ioChip 8255, default)

- $00 = PA input: pad byte, bits 0-5 active low (up, down, left, right,
  trigger 1, trigger 2), bits 6-7 read 1. $01 = PB output latch (reads back;
  the probe sees its $AA/$55 there). $02 = PC output latch; bit 0 is the
  speaker, and the latch reads back so Isizu's RES/SET toggle works. $03 =
  control register.
- The control word is decoded properly, not matched against one constant:
  bit 7 mode set, then PA direction from bit 4, PB from bit 1, PC upper and
  lower from bits 3 and 0. Both values seen in the wild, $9A (Cate, z88dk,
  Lowry) and $90 (Isizu), decode to mode 0 with PA input, PB and PC output.
- Not modelled: modes 1 and 2 (strobed/handshake I/O), and the real 8255's
  control-register read behaviour (the control port here returns $FF).
  Writes to ports configured as inputs are stored but not driven.

### Original machine, Zilog Z80PIO (ioChip Z80PIO)

- Control writes with low nibble $F set a port's mode from bits 7-6: $4F is
  A input, $0F is B output. PA reads the pad as input (direction mask
  respected: input bits from the pad, output bits from the latch); PB bit 0
  is the speaker, with latch readback; PB reads back its latch.
- A control-port read returns a mode composite (port A mode | port B mode
  >> 4), CSP's rule, which is not $AA or $55 at probe time - what the
  startup probe needs to pick the PIO branch. Other control writes
  (interrupt vectors, masks) are stored nowhere; the INT line is unwired,
  and $4F has interrupt enable clear anyway.
- Not modelled: the full PIO status byte, interrupt logic and vectors. No
  surveyed program depends on them.

### TV Game 2 (machine Z80TVG2)

- $00 = player 1 pad, $01 = player 2 pad (same active-low layout, bits 6-7
  read 1), $02 = speaker bit 0 on write. $03 has no device: writes ignored,
  reads $FF.
- Port $02 reads $FF: the speaker latch (74LS375) has no buffer back to the
  data bus and the bus lines are pulled up (verified from the TVG2 KiCad
  schematic). Isizu's RES/SET toggle produces the same bit 0 either way, so
  no software can tell the $FF read from the latch.
- The common startup probe is harmless by design on the TV Game 2: the $AA
  written to port $01 is ignored (port 1 is an input), the read-back has
  bits 6-7 set and so can never equal $AA or $55, and the PIO setup writes
  land nowhere. The core's TV Game 2 takes that PIO branch, as the hardware
  does.

## Controllers and input timing

- Chimera buttons are written into guest memory once before each frame as
  one active-low byte per player; a read of port $00 returns it (and port
  $01 on the TV Game 2 returns player 2's). Input is sampled at frame
  granularity, which is what a TAS movie records. The pad is a two-button
  Sega Master System layout: six buttons per player.
- Lag reporting: a read of port $00 (and of port $01 on the TV Game 2) marks
  the frame as having polled the pad and calls Chimera's input-poll callback.
  Port $01 reads on the 8255 machine are the PB latch, not a pad, and do not
  count. Programs poll in their main loop with no frame sync, so lag frames
  are normal; a program that never reads has every frame counted as a lag
  frame.

## Video and frame timing

- Picture: one bit per pixel, 30 bytes per scanline, bit 0 of a byte is the
  leftmost pixel (LSB first is confirmed in hardware by the 74LS151 mux
  wiring, and agreed by the other emulators and z88dk). Rendered window:
  176x226 from VRAM $C040 at the frame's end, display aspect 140:113 on
  screen (CSP's pixel aspect over the window).
- Raster from the schematic and EPROM: one free-running 16-bit counter
  clocked by PIX_CLK; during video fetch the VRAM address is counter bits
  3-15; the EPROM (addressed by bits 4-15) puts out SYNC on D0, high for 32
  pixels every 240, 251 short pulses plus a long 318-step vertical sync run
  per pass. There is no blanking gate: PIX_ENABLE only blanks the mux while
  the CPU accesses VRAM. Every toolchain's visible window is a crop of that
  one raster:
  - Isizu's constants: 176x220 from $C0F4 (TV lines 18-237).
  - CSP and z88dk: 176x210 from $C040 (lines 12-221).
  - Lowry: 168x210 from $C1E4 (lines 26-235), which he notes can be shifted
    to match a TV's offset.
  - Cate's renderer: 160x200 at GRam $C16D (or $C25D in four games), lines
    about 22-231 (or 30-229).
  The core renders the union 176x226 from $C040 (TV lines 12-237, columns
  64-239), so no toolchain's picture is cut. The V-sync region hides VRAM
  offsets $1C3A-$1EB5, which no toolchain's picture reaches.
- Frame timing: 4,000,000 CPU cycles a second, 60 frames a second. Frame n
  is floor((n+1)*4000000/60) - floor(n*4000000/60) cycles (66,666/66,667),
  consecutive slices of one continuous cycle timeline. The CPU is stepped an
  instruction at a time to the frame boundary; instructions are never split
  at a boundary, so one may finish just past it inside the frame's work.
  The picture is taken from VRAM after the frame's last instruction.
- Deliberately not modelled: beam timing and CPU/VRAM contention during a
  fetch. The video clock is a 74LS122 oscillator with a 20K trim pot in
  series with 10K into 27 pF - pulse widths from about 86 ns to 259 ns, so
  the real rate is trimmed toward an NTSC-ish picture and is not locked to
  the 4 MHz CPU crystal. No signal from the video side reaches the CPU
  (there is no interrupt or status), so software cannot observe the beam
  position or the exact pixel rate. On hardware a CPU VRAM access blanks
  the output and can tear the byte being fetched; the core snapshots VRAM
  at frame end instead. VRAM contents, the only thing software sees, are
  the same either way. The composite waveform itself is outside the core.

## Sound

- The machine's sound is one bit: port $02 bit 0. The core timestamps each
  level change at the third T-state of the OUT I/O cycle (where the write
  strobe falls), and samples the level content by cycle time at 32,768 Hz
  into integer samples: each sample is the share of its exact cycle window
  (4,000,000 / 32,768 cycles) that the level was high, scaled to the
  16-bit range and duplicated to both channels. 600 frames hold exactly
  327,680 samples; native and sandbox produce the same samples byte for
  byte; the resampling remainder and accumulator live in guest memory.
- The lowPass project setting (bool, default on; read at Init only; recorded
  by a movie) adds a one-pole integer filter that moves each sample a
  quarter of the way toward the new value (about 1.5 kHz at 32,768 Hz),
  softening the 1-bit edges' aliasing. Off is the raw level. Its state is
  plain guest memory, so a savestate keeps it mid-note.
- Not modelled: the analog output path (the divider/mixer, the 390 ohm mix
  from the cartridge AUDIO_DIV pin, the transistor and the television), and
  the cartridge audio-input pin itself. The low-pass filter is an emulator
  setting, not a hardware feature.

## Loading and media

- One ROM slot. Raw .rom/.bin images load at $0000, up to 32 KB, short
  files $FF-padded. Intel HEX (.hex/.ihx by extension, or detected by a
  leading ':' record) is accepted as Isizu distributes his games that way:
  flattened to the same 32 KB image, checksum-verified per record, record
  types 00/01/02/04 understood. A malformed file refuses with error.bad_hex;
  data past $7FFF refuses as error.too_long with the effective image size;
  an empty file refuses as error.too_short. The gate loads the test program
  as HEX by extension and by sniff and checks the run matches the binary
  run's digests; Isizu's TV8255.HEX was also compared directly with its
  .bin run and matched.
- No firmware, no saved data, no real-time clock. time() is defined to
  report no time passing, so nothing in the core reads the host clock.

## Savestates, determinism and debugger tools

- The core is deterministic: integer arithmetic throughout, fixed CPU
  instruction order, no host clock or random source, identical behaviour in
  the native reference and the sandboxed build. The gate compares native and
  sandbox digests of memory, picture and sound each report frame, with
  presses, and after state saves/loads.
- Savestate contents: everything the machine is - ROM image, system RAM,
  video RAM, the CPU's whole object (registers, alternate set, R, I, IM,
  IFF, halted state, instruction pointers), chip latches/direction/mode
  state, joypad bytes, frame counter and audio accumulator and filter state.
  The picture buffer, the rendering switch, the input-poll flag and the
  debugger tables are invisible memory (in no savestate), so a state stored
  with drawing off equals the same frame drawn. Tested: a state saved and
  loaded every frame changes nothing; a state moved to a new sandbox
  half way changes nothing; rewinding to a state at frame 800 from frame
  1200 repeats the following frames. Chimera's separate turbo-states
  check (drawing off) was not run here; the split is by construction
  (the picture buffer and rendering switch are invisible memory).
- Debugger surface: CPU trace (PC, opcode and operand bytes, AF/BC/DE/HL/
  IX/IY/SP; recorded at the fetch hook, operand bytes collected by
  address; buffer and counters invisible), 22 Z80 registers readable and
  writable (A, F, B, C, D, E, H, L, alternates, IX, IY, SP, PC, I, R), and
  memory watches: execute/read/write, 64 addresses a kind, any-address,
  replaceable read and write bytes (GetMemoryCallbackReplaceable 6), with
  PC of the hitting instruction. An opcode fetch is not a data read; pokes
  do not count as writes. Tested: trace native equals sandbox and equals
  the Trace Logger output in Chimera's window word for word; watches fire,
  replace and survive state loads as the engine expects; watch and trace
  switch-on changes no digest; the table refuses a 65th entry.
- Memory domains: "ROM" (32 KB), "RAM" (16 KB), "VRAM" (first 8 KB of
  $C000-$FFFF); system bus is the full 64 KB view.

## What was tested, and what was not

Tested by this repository:

- The gate: 44 passed, 0 failed, 1 skipped. The skip is package:key-names,
  which needs Chimera's key_codes.inc source file that the CSX checkout used
  does not carry. Legs cover: the test program runs and counts, button bits,
  lag and no-pad twin, sound sample count and change with input, the
  low-pass setting (default equals explicit on, differs from off, first
  filtered sample a quarter of the raw, savestate continuation, sandbox
  equality, picture/memory unchanged), native-vs-sandbox digests, savestate
  every frame and across sandboxes, rewind, memory domains, Intel HEX load
  (extension and sniff), bad-HEX and HEX-too-long refusals, both chip
  detections, TV Game 2 port reads and player 2, watch exports/execute/read/
  write/value/replace/save-load/full-table/any-address/determinism, trace
  equality, the vendored CPU's interrupt/DAA/Fuse suites against zxpoly's
  recorded counts, refused files (none, empty, too long), Chimera's headless
  runner project and input polls, and the game legs below.
- Chimera's own package checks: 20/20 on the package alone (readability,
  guest ABI, factory, key bindings, pictured controller, version stamp,
  setting declarations, option labels, setting types, mnemonics and
  headers).
- Frontend window test under CSX: the test program and the trace leg (Lua
  Trace Logger opened, logged 10 frames and stopped: 44,690 lines word for
  word the harness runner's trace), with RAM compared to the headless
  runner; local games also ran there.
- Local programs in tests/games-local (not committed): Aerial and Cacorm
  (Cate-built), GalaxyFly and Scramble Attacker 8255 builds (Isizu),
  Scramble Attacker's PIO build on the Z80PIO setting, and Scramble
  Attacker as Intel HEX - each 2,000 frames, native and sandbox identical;
  the HEX run is byte-identical to the .bin run when compared directly.
- Cross-check against eZ80TVGAME: the released z80tvgame_i8255.exe (6 Dec
  2026 build from Takeda's binary archive) was made to load a cartridge by
  seeding [RecentFiles] RecentCartPath1_1 in its ini (the exe ignores a
  command-line path) and posting WM_COMMAND ID_RECENT_CART1 (43023) to its
  window. Its client area is 176x232 (176x210 picture plus a 22-line
  status strip). Four programs were run in both emulators and their 176x210
  picture region compared in full: Lowry's TEXTDISP.BIN, Inufuto's
  Aerial.bin, Isizu's Scramble Attacker (8255) and a test ROM that fills
  VRAM $C000-$DFFF with the address low byte (all 176 columns lit) and
  runs forever. Every one of the 36,960 pixels matched once one CSP
  behaviour is accounted for: CSP shifts each row 2 pixels right. Its
  memory.cpp draws with `dest = get_screen_buffer(y) - 30` and x from 32,
  so the first pixel lands at buffer column 2, not 0; the rightmost 2
  pixels of row y spill into columns 0-1 of row y-1 (the DIB is bottom-up)
  and the last row's first 2 pixels are never written. That is a defect in
  CSP's renderer, not in the VRAM mapping: the pattern ROM's VRAM bytes
  match our core's 176x226 picture at every pixel with zero exception, and
  CSP's capture is exactly that picture shifted 2 pixels with that wrap.
  The remaining 16 rows of our window (lines 210-225) lie outside CSP's
  210-line picture, which is why our window shows more of TEXTDISP's last
  line than CSP does. This cross-check covers the picture of four
  programs, including program execution and 8255 setup on static screen
  states; CSP's sound, timing and input were not compared.

Not proven or not done:

- No comparison against real hardware was made: no audio capture, no video
  timing measurement, no oscilloscope of the speaker. The hardware claims
  come from the schematic, the EPROM dump and the released sources.
- The eZ80TVGAME cross-check covers the picture of four programs on static
  screens; it says nothing about sound, timing or input, and no comparison
  against vdmgr was made. (The CSP screen offset described above is CSP's
  own drawing offset, confirmed in its source, not a difference between
  the two emulators' VRAM mapping.)
- No game was played through. The six local programs ran 2,000 frames each
  (with presses scheduled by the gate); that shows the machine runs them and
  the sandbox matches the native build, not that every screen or feature was
  exercised.
- The full CPU test suites (ZEXALL, ZEXDOC, Raxoft, Woodmass, timing,
  singlestep) are not in the automatic gate; only the recorded numbers from
  zxpoly's baseline exist for them, and the singlestep corpus is absent.
- Out of scope by decision: multicarts and bank-switched cartridges, the
  cartridge audio input, the analog audio and composite video paths, power-on
  RAM garbage, real PIX_CLK frequency and beam/CPU VRAM tearing.

## Practical bottom line

For tool-assisted speedruns the important properties hold: the machine's
own cycle time defines every frame; inputs are taken once per frame and
only from the movie or controls; lag is reported from the pad read; audio
and video are integer-deterministic and the same in native and sandbox
builds; savestates carry the complete machine; the trace, registers and
watches are real and side-effect free. Where the core departs from the
soldering iron, the difference is unobservable to a Z80 program or outside
the scope named above. If a future program turns up that uses a 8255 mode 1/2
feature, a PIO status bit, interrupts, bank-switched ROM, or the cartridge
sound pin, that is the trigger to extend the model as a tested change - not
a silent fix.
