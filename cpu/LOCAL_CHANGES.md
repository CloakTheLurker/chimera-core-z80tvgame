# Local changes to the vendored CPU

Two kinds of change are expected here: the platform's hooks, added to the
memory and port paths, and nothing else. Every one is written down with what it
is for, and the test suites must print the same numbers as `tests/results/`
afterwards (they do; see `docs/PLAN.md`).

## 1. The memory handler (`z80/z80.h`, `z80/z80.cpp`, `z80/z80_opcodes.cpp`)

UnrealSpeccyP's core reaches memory through `eMemory`, whose `Read` and `Write`
are inline and non-virtual. ZX-Poly needs to see and sometimes change every
memory access:

- the **register window**: after a local reset, the first three memory reads
  after an M1 at address 0 return the module's registers 1-3 instead of memory,
  which is how the platform tells a module its role (the reference's
  `ZxPolyModule.readMemory`);
- **write masking**: a module's register 0 can disable its memory writing, and
  the ROM window is writable only under two conditions of 7FFD and 3D00
  (`ZxPolyModule.writeMemory`).

So the core grew an optional handler:

    class eHandlerMemory
    {
    public:
        virtual void Z80_M1(word pc) = 0;                          // an instruction is starting
        virtual void Z80_Fetch(word addr) {}                       // an opcode or operand byte is about to be read
        virtual byte Z80_MemRead(word addr, byte value, int t) = 0; // may return a different byte
        virtual bool Z80_MemWrite(word addr, byte* value, int t) = 0; // false suppresses the store
    };

It is null by default; `Fetch`, `Read`, `Write` and `Step`/`StepF` test it, so an
unset handler costs one branch per access and changes nothing. The bus observer
sees the byte that ends up on the bus, as it should.

`Z80_Fetch` is the debugger's hook (2026-12-13). `Fetch` calls it immediately
before its own read, so the memory handler can tell an opcode byte from a data
read even when a data read happens to be at the byte about to be fetched. The
operand bytes are read with `Read(pc++)`, not `Fetch`, so the adapter treats a
read between the instruction's first byte and the PC as an operand; see
`core/debug.cpp`. The default does nothing, so a handler that does not care (the
differential's and the suites') is unchanged. The suites print the same numbers
as `tests/results/` afterwards, and the differential still matches the
reference (195 of 200 and 491 of 500 cases compared, 5 and 9 not comparable by
design).

Why not the bank table instead: the window's substitutions can land on any
address, so there is no bank pointer that could stand in for them, and a write
has to be refused *before* `eMemory::Write` runs.

## 2. Nothing else

`eHandlerIo` has a read callback only; port writes go to `eDevices`, which is
why the machine's modules each own a small device that forwards writes to the
board (see `core/board.h`). That is a use of the existing interface, not a
change to it.

The HALT shortcut in `z80_op_noprefix.h` (`Op76`) burns the rest of a frame when
`frame_tacts` says there is one. The machine constructs its CPUs with
`frame_tacts = 0` (`core/cpu.cpp`), so HALT spends its own four T-states and the
board sees the halt; no source change was needed.

## Reproducing

    meson setup build/native . && meson compile -C build/native
    tools/run-cpu-tests.sh          # full run, writes build/cpu-tests-results/

The suites are deterministic: the numbers for the vendored tree are the ones in
`cpu/tests/results/`, and the comparison is by suite and case, not by eye.
