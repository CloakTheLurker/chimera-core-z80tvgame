# Building

This core is built on Linux. The result, `core.wbx`, is one file that runs in
Chimera on Linux and on Windows.

## What is needed

- GCC 13 or newer (C and C++), meson, ninja, git, python3.
- A checkout of Chimera with miniBox built, with its C++ guest toolchain
  (Chimera's `AGENTS.md`, "Build"). Below, `<miniBox>` is its
  `extern/chimera-common-minibox` folder.
- On this machine: WSL (Ubuntu), with this checkout reached as
  `/mnt/c/Users/admin/Documents/AIOpenChamber/Chimera Dev/chimera-core-z80tvgame`
  - quote the path everywhere, it has spaces. `core.autocrlf=false` must hold
  in this repo, or the `.sh` scripts arrive with CRLF endings and dash
  refuses them.
- In WSL on this machine, `wsl -e bash` resolves to Git Bash through the
  Windows PATH; use `wsl -d Ubuntu -e bash -lc '...'` instead.

## The Z80's source

`cpu/` is chimera-core-zxpoly's vendored tree, copied as it stands there:
the QuickerSpeccyP fork of UnrealSpeccyP's Z80 (commit `29df5a9` short),
with zxpoly's hooks. `cpu/README.md` says what is where and
`cpu/LOCAL_CHANGES.md` records zxpoly's changes; this repository adds none
of its own. If the CPU ever needs a hook for this machine, it is added the
zxpoly way: recorded in `cpu/LOCAL_CHANGES.md`, with the suites in
`cpu/tests/` still printing zxpoly's recorded numbers
(`cpu/tests/results/`).

The SingleStep corpus (106 MB) is not vendored. Without it the
singlestep suites are not registered and meson says so; the interrupt,
DAA and Fuse suites run from the committed data.

## The two flavors

- `native`: for the host. `run-native` is the reference the tests compare
  the sandbox with.
- `guest`: for miniBox's sandbox. This is `core.wbx`, and `run-wbx` runs it.

```sh
meson setup build/meson-native -Dminibox_dir=<miniBox> && ninja -C build/meson-native
waterbox/setup-guest.sh -m <miniBox> && ninja -C build/meson-guest
```

Both runners take a work folder that holds what the sandbox would see: the
program under its name, a file `slots` (`{"game":["game.bin"]}`) and a file
`settings` (for example `{"machine":"Z80TVG2"}` or
`{"machine":"Z80TVG","ioChip":"Z80PIO"}`). `waterbox/gate-harness.h` lists
the options they share (`--frames`, `--report`, `--press`, `--inputs`,
`--watch`, `--vid-out`, `--av-stream`, `--dump-domain`, `--list-panel`,
`--trace-out`, `--dump-registers`, `--set-register`, `--rerecord`,
`--session`, `--rewind`, `--memwatch`, `--memreplace`,
`--count-input-polls` is the engine runner's).

## The package

```sh
waterbox/build-package.sh -r <chimera checkout>
```

builds the sandbox core and writes `build/Cores/z80tvgame.chimeraCore` in that
checkout. `tests/make-project.py` writes a project for a program, which
Chimera's `chimera-run --project` then plays.

## The tests

```sh
CHIMERA_ROOT=<chimera checkout> bash waterbox/run-gate.sh
TMPDIR=$PWD/build/t bash tests/run-frontend.sh --chimera-root <chimera checkout>
```

The gate runs everything with no file of anyone's:
`tests/make-testprog.py` writes a Z80 TV Game program of this repository's
own (machine code assembled in the script) that runs the startup probe,
records the detected chip, counts its loops, echoes both pads and the
speaker readback, and probes VRAM readability; `tests/results.py` reads
what it left in the RAM domain at $8000. The legs cover both I/O chips,
the TV Game 2's second pad, lag frames, the sound sample count, native
against sandbox digests, savestates (every frame, across sandboxes, and
rewound), the memory watches (execute, read and write, with byte
replacement), the trace, refused files, Chimera's headless runner, and
the vendored CPU's own interrupt/DAA/Fuse suites against zxpoly's
recorded counts. A skip is not a pass. Each leg was broken on purpose
once and seen to fail while it was written (docs/SCOPE.md and the commit
history say how).

`tests/games-local/` may hold .ROM/.BIN programs of yours (ignored by
git); each runs 2,000 frames through both runners. Without any there,
that one test SKIPs.

The frontend test runs the package in Chimera's window, headless (no
display is needed): the Qt window (`tools/ci-chimera.sh` build), or CSX's
`Chimera.exe` under mono with an Xvfb when no display answers, driven by
Lua (`tests/frontend-ram.lua`, `tests/frontend-trace.lua`). It plays the
test program and each local game for 300 frames with Fire and Down
pressed, and compares the RAM domain the window leaves with the headless
runner's; the trace leg compares the window's Trace Logger output with
the harness runner's trace word for word, and SKIPs with its reason on a
frontend whose Lua has no trace library.

Chimera's own checks of a package (the gate's `package:contract` leg
runs these on a folder holding only this package):

```sh
# CSX checkout: mono, the folder as the argument
LD_LIBRARY_PATH=<chimera>/build/dll:<chimera>/build mono <chimera>/build/Chimera.TestPackages.exe <folder with the package>
# upstream Chimera: the native binary, the folder in the environment
CHIMERA_CORES_DIR=<folder with the package> <chimera>/build/meson-linux/source/ui/test-packages
```

run in the Chimera checkout. On CSX the frontend test above also needs
a short `TMPDIR` (the socket path CSX opens is capped at 108
characters): `TMPDIR=/tmp bash tests/run-frontend.sh ...`.
