# chimera-core-z80tvgame

The Z80 TV Game (Mr. Isizu's 1987 homebrew console) and the
Z80 TV Game 2 as cores for Chimera
(https://github.com/ToolAssisted-run/chimera), a frontend for
tool-assisted speedruns. It produces one file,
`z80tvgame.chimeraCore`: the machine written for this repository,
the Z80 vendored from chimera-core-zxpoly, a small program around
them running inside Chimera's sandbox (miniBox), and the
declarations Chimera reads (buttons, machines, file types).

- **Z80 TV Game** (machine `Z80TVG`): Z80 at 4 MHz, 32 KB cartridge
  ROM, 16 KB system RAM, 8 KB of 1-bit video RAM, a two-button
  pad and a 1-bit speaker. The I/O chip is selectable
  (`ioChip` setting): Intel 8255 (default) or Zilog Z80PIO -
  programs probe for theirs at startup, and Isizu's own games
  exist in a build for each.
- **Z80 TV Game 2** (machine `Z80TVG2`): the compatible successor
  with discrete 74LS I/O and a second pad on port 1.
- The picture is 176x226 taken from video RAM at the frame's end
  (the video circuit free-runs against the CPU, so nothing
  software can observe depends on the beam), aspect 140:113.
  ROMs are raw `.rom`/`.bin` images of at most 32 KB loaded at
  $0000, or the same program as an Intel HEX file (`.hex`/`.ihx`,
  as Isizu distributes his games; checksummed records, flattened
  to the same image); there is no firmware.
- Sound is the speaker level sampled by cycle time at 32,768 Hz,
  with a one-pole low-pass filter (about 1.5 kHz) as the
  `lowPass` project setting, on by default; turn it off for the
  machine's raw square edges.

Read docs/SCOPE.md for the machine and the verified hardware
facts (raster mapping from the sync EPROM and schematic, the
full I/O survey of all released game sources, the VRAM-read
probe), docs/ACCURACY.md for what is exact, modelled only as
far as released software can tell, unmodelled or unproven,
docs/BUILDING.md for building, and AGENTS.md for the rules and
the decisions already taken.

## Layout

- `cpu/` - the vendored Z80 from chimera-core-zxpoly (the
  QuickerSpeccyP fork of UnrealSpeccyP's Z80), with its test
  suites and recorded results. `cpu/README.md` says what is
  where; `cpu/LOCAL_CHANGES.md` records zxpoly's changes.
- `waterbox/cinterface.cpp` - the machine: memory map, both I/O
  chip models, the TV Game 2's ports, speaker sampling and the
  low-pass filter, the picture, frame loop, and the trace,
  registers and watch exports.
- `waterbox/waterbox.config` - machines Z80TVG and Z80TVG2, the
  `ioChip` and `lowPass` settings.
- `tests/` - its own test program (`make-testprog.py`, Z80 code
  assembled in the script); no game is committed.
  `tests/games-local/` may hold ROMs of yours (ignored by git)
  for the gate's game legs.

## Build and test

```sh
meson setup build/meson-native -Dminibox_dir=<miniBox> && ninja -C build/meson-native
waterbox/setup-guest.sh -m <miniBox> && ninja -C build/meson-guest
waterbox/build-package.sh -r <chimera checkout>
CHIMERA_ROOT=<chimera checkout> bash waterbox/run-gate.sh
TMPDIR=/tmp bash tests/run-frontend.sh --chimera-root <chimera checkout>
```

This core is built on Linux (in WSL on this machine); see
docs/BUILDING.md. Run the gate before every commit that touches
what it covers, and say in the commit what it printed.

## AI assistance

This core was written with AI assistance: an AI coding agent
(Muse Ember 1.1) did the implementation, tests and documents
under the repository owner's direction. The owner set the scope
and made every decision that mattered - the two machines, both
I/O chips, the picture window, the licence and the publishing -
and the hardware claims here are the ones checked against the
schematic, the sync EPROM and the released game sources, not
taken on trust (docs/SCOPE.md records each verification and
what is still unproven). Treat the code as any other: read it,
run the gate, and judge it on what it does.

## Status

Built and gated. The gate ends 44 passed, 0 failed, 1 skipped
(the key-name check needs a `key_codes.inc` CSX does not carry);
the frontend test ends 7 passed under CSX, including the Trace
Logger leg. Six local games run through both runners, Isizu's
PIO build and his Scramble Attacker as Intel HEX among them.
Publishing and the roster row in Chimera are the owner's to
decide.
