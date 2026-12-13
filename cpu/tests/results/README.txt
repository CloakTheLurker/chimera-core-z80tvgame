Z80 test results for the patched Unreal Speccy Portable core
=============================================================

Each <suite>.txt file has three sections:
  PASS  every test case that passed, one per line
  FAIL  every test case that failed, with the reason
  SKIP  cases the suite itself skipped (not counted as passes or failures)

run.log is the console output of the run that produced these files.

Summary (8741 passing cases in total, plus 52 failures)
-------------------------------------------------------
Suite                      Passed  Failed  Skipped  File
zexall                         67       0        0  zexall.txt
zexdoc                         67       0        0  zexdoc.txt
raxoft-V1_0-*                 912       0        0  raxoft-V1_0-*.txt
raxoft-V1_2A-doc/docflags/
  memptr                      468       0       12  raxoft-V1_2A-*.txt
raxoft-V1_2A-ccf/flags/full   462       6       12  raxoft-V1_2A-*.txt
woodmass-flags                 47       0        0  woodmass-flags.txt
woodmass-memptr                58       0        0  woodmass-memptr.txt
daa                          2048       0        0  daa.txt
fuse                         1350       6        0  fuse.txt
singlestep                   1606       4        0  singlestep.txt
singlestep-bus               1610       0        0  singlestep-bus.txt
zx-timing                      36      36        0  zx-timing.txt
interrupt                      10       0        0  interrupt.txt

singlestep-bus: checks only the memory and IO access schedule. Each access
must happen at the right T-state (index in the SingleStep data), with the right
kind, address and data. All 1610 cases pass: the core times every memory cycle
at 3 T-states and every IO cycle at 4, with internal cycles in between.

zx-timing: 30 uncontended cases and 6 contended cases pass. The harness applies
a 48K ULA contention model (memory 0x4000-0x7FFF, IO ports with high byte
0x40-0x7F) with the contention pattern applied after the first T-state of each
memory cycle. The remaining contended cases differ in loop/R/SP counts, so the
model is close but not exact. Several uncontended cases also fail on R, loop or
SP counts.

interrupt: all 10 cases pass. The port asserts the architectural facts at
instruction boundaries (interrupt modes 0/1/2, IFF state, stack contents and
return address, HALT latch and release, EI delay, overlapped instructions).
The C# suite also asserts the bus cycle type of every T-state; that part is not
reproduced because the core still executes whole instructions.

Regenerate
----------
  cd build-tests
  usp_z80_tests --report ../tests/results

The full run takes about 8 minutes, most of it in ZEXALL and ZEXDOC.
Run one suite with:  usp_z80_tests --suite singlestep-bus --report ../tests/results
