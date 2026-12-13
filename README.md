# chimera-core-z80tvg

The Z80 TV Game (Mr. Isizu's 1987 homebrew console) and the
Z80 TV Game 2 as cores for Chimera
(https://github.com/ToolAssisted-run/chimera), a frontend for
tool-assisted speedruns.

Status: scoped and verified (2026-12-13), not yet built. Read
docs/SCOPE.md: the machine, the two I/O chips (8255 and Z80PIO)
and the TV Game 2's discrete ports, the vendored zxpoly Z80,
the frame and sound rules, and the test plan. The hardware
verifications are done - raster/EPROM mapping, full I/O survey
of all released game sources, VRAM-read probe, memory map -
and recorded in the scope.

Layout planned, on the chimera-core-minima68 template:

- `cpu/` - the vendored Z80 from chimera-core-zxpoly (pinned
  there at QuickerSpeccyP 29df5a9), with its suites.
- `waterbox/cinterface.cpp` - the machine: memory map, both I/O
  chips, TV Game 2 ports, speaker sampling, picture.
- `waterbox/waterbox.config` - machines Z80TVG and Z80TVG2.
- `tests/` - its own test program; no game is committed.
