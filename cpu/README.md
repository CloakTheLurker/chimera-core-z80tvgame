# cpu/ - the Z80, vendored

What is here is the Z80 of [UnrealSpeccyP](https://github.com/djdron/UnrealSpeccyP)
as it stands in the **QuickerSpeccyP** fork
(`C:\Users\admin\Documents\AIOpenChamber\QuickerSpeccyP\UnrealSpeccyP-Fork`,
commit `29df5a9`, 2026-10-21). That fork is the accuracy work on the same core:
per-cycle memory and IO timing, a bus observer, contention hooks, the Q
register, MEMPTR, the SCF/CCF and block-op flags, the undocumented IM 0
encodings, the IM 2 acknowledge byte, and a headless harness with the results
recorded.

The alternative was the baseline UnrealSpeccyP Z80 that the other core in this
workspace carries. It is less accurate: the fork exists because of the
differences, and its `tests/results/README.txt` lists them. The owner chose the
fork (2026-11-17).

## What is vendored, and why the layout is kept

    z80/                 the core: z80.cpp, z80_opcodes.cpp, z80_op_tables.cpp, the opcode headers
    devices/device.h     eDevice, eDevices: the port dispatch the core calls
    devices/device.cpp
    devices/memory.h     eMemory, eRom, eRam: the bank table the core reads through
    devices/ula.h        eUla: the core calls Write(tact) on every memory write
    platform/endian.h
    std.h, std_types.h   byte, word, dword, SAFE_DELETE
    tests/               the headless runner, the suites, their data, and the recorded results

The directories keep the fork's shape because the vendored code includes its
neighbours by relative path (`../devices/memory.h`, `../../std.h`, ...). Moving
a file breaks the build, not the test: it fails to compile.

## The test runner

`tests/` is the fork's suite port: MrKWatkins' EmulatorTestSuites as C++, run
against the real core with a flat 64K machine. `meson` builds it as
`zxpoly-cpu-tests` and runs the two fast suites; the whole run is
`tools/run-cpu-tests.sh` (about eight minutes, most of it ZEXALL and ZEXDOC).

The data:

    tests/data/Program/                     MrKWatkins.EmulatorTestSuites.Z80/Program (committed)
    tests/data/Instruction/DAA, Fuse         the small instruction corpora (committed)
    tests/data/Instruction/SingleStep/       1,617 files, 106 MB: too large to commit, git-ignored
    tests/MrKWatkins.EmulatorTestSuites.ZXSpectrum/Timing/
                                            the 48K timing suite's snapshot and screens (committed)

The SingleStep corpus is put in place by `tools/link-cpu-test-data.sh`, which
points the ignored directory at a checkout of the EmulatorTestSuites (0.9.4).
Without it the singlestep suites report a missing directory and the rest runs.

`tests/results/` is the fork's recorded run, and it is the baseline: a change to
the CPU that lowers any number is a red test, not a footnote. `cpu/LOCAL_CHANGES.md`
says what this repository changed and why, and the suites are expected to print
the same numbers after it.

## Licence

GPL-3.0-or-later, the same as UnrealSpeccyP and the fork. The header of every
vendored file carries it. `LICENSE` at the root of this repository covers the
adapter, the board and everything else here.
