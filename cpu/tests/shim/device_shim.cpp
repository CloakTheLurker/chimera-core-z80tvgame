// Test-only device layer.
//
// The real devices (memory.cpp, ula.cpp, ...) pull in the platform, UI, ROM and
// snapshot code. The Z80 core only needs a handful of device entry points, so the
// test build links the real z80/ core and devices/device.cpp against this shim.
// Nothing here is used by the emulator itself.

#include <climits>
#include "../../std.h"
#include "../../devices/memory.h"
#include "../../devices/ula.h"

// ---- eMemory: bank tables are set up by TestMemory (see z80_harness.cpp).
eMemory::eMemory() {}
eMemory::~eMemory() {}
void eMemory::SetPage(int, int) {}
int eMemory::Page(int) { return 0; }

// ---- eRom: no ROM paging in the flat test machine.
void eRom::Init() {}
void eRom::Reset() {}
bool eRom::IoWrite(word) const { return false; }
void eRom::IoWrite(word, byte, int) {}

// ---- eUla: no screen or contention. prev_t is kept at INT_MAX so that the
// inline Write(tact) never reaches UpdateRay().
eUla::eUla(eMemory* m)
	: memory(m), line_tacts(0), paper_start(0), border_color(0), first_screen(false)
	, base(NULL), screen(NULL), colortab(NULL), timing(NULL), prev_t(INT_MAX)
	, frame(0), mode_48k(false)
{
}
eUla::~eUla() {}
void eUla::Init() {}
void eUla::Reset() {}
void eUla::FrameUpdate() {}
bool eUla::IoRead(word) const { return false; }
bool eUla::IoWrite(word) const { return false; }
void eUla::IoRead(word, byte*, int) {}
void eUla::IoWrite(word, byte, int) {}
void eUla::UpdateRay(int) {}
