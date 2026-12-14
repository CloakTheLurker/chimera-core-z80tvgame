# AGENTS.md - Z80 TV Game core for Chimera

This repository builds the Z80 TV Game and Z80 TV Game 2 as cores for
Chimera (https://github.com/ToolAssisted-run/chimera), a frontend for
tool-assisted speedruns. It produces one file, `z80tvgame.chimeraCore`:
the machine written for this repository, a vendored Z80, a small
program around them running inside Chimera's sandbox (miniBox), and
the declarations Chimera reads (buttons, machines, file types). Its
machines are Mr. Isizu's 1987 homebrew Z80 TV Game - with either of
its two I/O chips (Intel 8255 or Zilog Z80PIO) selectable - and Alex
Lowry's two-player-compatible Z80 TV Game 2.

Read docs/SCOPE.md (the machine, the verified raster and I/O facts,
the decisions) and docs/BUILDING.md (build) before changing how the
core works.

## Layout

- `cpu/` - the Z80, vendored from chimera-core-zxpoly's `cpu/` tree
  (the QuickerSpeccyP fork of UnrealSpeccyP's Z80), with its test
  suites and recorded results. `cpu/README.md` says what is where;
  `cpu/LOCAL_CHANGES.md` records zxpoly's changes to it. This
  repository adds no change of its own: a hook it ever needs is
  recorded there and the suites must print the same numbers after.
- `waterbox/cinterface.cpp` - the machine and the program around it:
  the memory map, both I/O chip models and the TV Game 2's discrete
  ports, the speaker level sampled by cycle time, the picture taken
  from video RAM at the frame's end, and the trace/watch/register
  exports. It is what Chimera's engine calls.
- `waterbox/device_layer.cpp` - the no-op base classes the vendored
  Z80 expects (the same stand-ins zxpoly's core and the CPU test
  harness use; the test runner links its own shim).
- `waterbox/waterbox.config`, `file_slots.json`,
  `default_keybinds.json`, `package-licenses.json` - what the package
  declares. `LICENSE.txt` is this repository's licence notice,
  `COPYING` holds the full GPL-3 text, and `cpu/LICENSE` is the
  vendored Z80's own notice.
- `waterbox/run-native.c`, `waterbox/run-wbx.c` - the native runner
  and the sandbox runner. They take the same options and print the
  same lines (`waterbox/gate-harness.h` is the part they share).
- `waterbox/*.sh` - `setup-guest.sh` (configures the sandbox build),
  `build-package.sh`, `run-gate.sh` (the test script).
  `apply-patches.sh`/`make-patches.sh` are stubs: there is no
  upstream submodule to patch.
- `tests/` - `make-testprog.py` (the test program, Z80 machine code
  assembled in the script) and `results.py` (reads what it left),
  `make-project.py`, `movie-txt.py`, `bgra-to-png.py`,
  `check-key-names.py`, `settings-config.py`, `run-frontend.sh` with
  its Lua helpers. `games-local/` holds ROMs of yours and is ignored
  by git.
- `build/` - every build output, ignored by git.

## Build and test (on Linux; WSL on this machine)

```sh
git submodule update --init   # only if a submodule is ever added; cpu/ is vendored
meson setup build/meson-native -Dminibox_dir=<miniBox> && ninja -C build/meson-native
waterbox/setup-guest.sh -m <miniBox> && ninja -C build/meson-guest
waterbox/build-package.sh -r <chimera checkout>
CHIMERA_ROOT=<chimera checkout> bash waterbox/run-gate.sh
TMPDIR=$PWD/build/t bash tests/run-frontend.sh --chimera-root <chimera checkout>
```

Build in WSL with paths quoted (this checkout's Windows path has
spaces); use `wsl -d Ubuntu -e bash` on this machine (`wsl -e bash`
finds Git Bash through the Windows PATH and fails).
`core.autocrlf=false` must hold in this repo, or the `.sh` scripts
arrive with CRLF endings and dash refuses them.

Run the gate before every commit that touches what it covers, and say
in the commit what ran, with the numbers. A new test is broken on
purpose once and seen to fail.

## Rules (summary; docs/SCOPE.md has the reasoning)

- The machine's own time: a frame is 1/60 second of it (66,666 or
  66,667 cycles, Bresenham pattern from the frame counter),
  `time()` says no time passes, and the sound is integer arithmetic
  at 32,768 Hz - the same numbers in both builds.
- The picture is taken at the frame's end (the video circuit
  free-runs against the CPU; nothing software can observe depends on
  the beam). The picture buffer and the input-poll callback are
  ECL_INVISIBLE; so are the trace buffer, the watch table and the
  memory-callback address, so a savestate carries none of them.
- Controls in two places that must agree: `waterbox/cinterface.cpp`
  and `waterbox.config` (`package:controls` checks).
- No program (game) is committed or used as a test input; test
  programs are this repo's own (`tests/make-testprog.py`), and local
  ROMs stay in ignored `tests/games-local/`.
- Nothing from another emulator: no movie, save or other file of
  another emulator's, not even for a test. eZ80TVGAME and MAME's
  driver were read as references when scoping; no code was copied.
- Plain language in commits, documents, comments; `.md` files ASCII.
- Commits: `type(scope): what changed`, body with what/why/tested +
  numbers, explicit paths staged, no amend, no force push.

## Decisions already taken (do not revisit silently)

- One package, two machines: Z80TVG (8255 default, Z80PIO selectable
  by the `ioChip` setting, shown only for that machine) and Z80TVG2.
- The picture is 176x226 from $C040, stride 30, LSB first: the union
  of the windows the toolchains write to (Isizu 176x220 at $C0F4,
  CSP/z88dk 176x210 at $C040, Lowry 168x210 at $C1E4, Cate's
  160x200 inside those), verified from the sync EPROM and the KiCad
  schematic. Display aspect 140:113 keeps CSP's pixel aspect.
- Video RAM reads back what was written (the mirror hardware;
  Scramble Attacker probes for exactly this). $E000-$FFFF reads
  $FF and takes no writes; no released source touches it.
- Port $02 reads back its latch on the original machine (Isizu's
  sound toggle needs it); on the TV Game 2 it reads $FF (the latch
  has no buffer to the bus, and the bus is pulled up).
- Chip models are minimal but faithful where software can tell:
  8255 direction bits decoded from the control word ($90 and $9A
  both occur), latch readback on output ports; PIO mode bits from
  $xF control words, control reads return the mode composite.
  Interrupt lines are never asserted (unwired on the board).
- The trace is recorded at the CPU's fetch hook with operand bytes
  collected by address; an opcode fetch is not a data read for the
  watches; pokes do not count as writes. Watches live in invisible
  memory (64 a kind, any-address at UINT64_MAX, replaceable reads
  and writes).
- The `lowPass` project setting (bool, default on) switches a
  one-pole integer low-pass filter (~1.5 kHz) on the speaker
  sound; its state is plain guest memory (in savestates), it is
  read at `Init` only, and a movie records it like every setting.
  Off is the raw 1-bit level.
- ROMs load as raw `.rom`/`.bin` or as Intel HEX (`.hex`/`.ihx`,
  or sniffed): Isizu distributes HEX, and both other emulators
  load it. Records are checksum-checked (types 00/01/02/04);
  a bad record refuses with `error.bad_hex`, data past $7FFF
  with `error.too_long`, like an oversize binary.

## What is the owner's to decide

Publishing, the roster row in Chimera, moving the vendored Z80 to
another commit, and anything a licence does not plainly allow.
