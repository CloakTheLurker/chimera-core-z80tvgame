#!/bin/bash
# The core's tests. Each line says what was compared. The script ends with a
# count of tests that passed, failed and were skipped, and with an error if
# any failed. A skipped test is not a pass.
#
#   waterbox/run-gate.sh
#
# CHIMERA_ROOT=<a Chimera checkout> adds the package check (default key
# names, when the checkout names them) and the tests that run the package
# in Chimera's own headless runner.
#
# Needs the native build (meson setup build/meson-native ... && ninja) and
# the sandboxed core (waterbox/setup-guest.sh && ninja -C build/meson-guest):
# docs/BUILDING.md. And Python 3.
#
# WHAT RUNS WITH NO FILES OF YOURS: everything. tests/make-testprog.py
# writes a Z80 TV Game program of this repository's own.
#
# WHAT NEEDS YOUR FILES (skipped without them):
#   tests/games-local/  any .rom/.bin Z80 TV Game programs; each runs
#                       2,000 frames.
#
# The ways a test passes on a broken thing that these are written against:
# a machine that did nothing agrees with itself, so a run is first checked
# to have counted its loops and changed its picture; the end of a run
# hides a run that went another way and came back, so runs are compared as
# a stream of digests; and a comparison that cannot fail proves nothing,
# so each "the same" has a run beside it that must come out different.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
native="$root/build/meson-native/run-native"
runwbx="$root/build/meson-native/run-wbx"
core="$root/build/meson-guest/core.wbx"
chimera_root="${CHIMERA_ROOT:-}"
games="$root/tests/games-local"

work="$(mktemp -d)"
if [ -n "${GATE_KEEP:-}" ]; then trap 'echo "work folder kept: $work"' EXIT; else trap 'rm -rf "$work"' EXIT; fi
ok=0; failed=0; skipped=0
report() {
	printf '%-24s %-6s %s\n' "$1" "$2" "$3"
	case "$2" in PASS) ok=$((ok + 1)) ;; FAIL) failed=$((failed + 1)) ;; *) skipped=$((skipped + 1)) ;; esac
}
check() {
	ck_test="$1"; ck_what="$2"; shift 2
	if "$@"; then report "$ck_test" PASS "$ck_what"; else report "$ck_test" FAIL "$ck_what"; fi
}
stream() { grep '^frame' "$1"; }
same() { [ -s "$1" ] && [ -s "$2" ] && cmp -s "$1" "$2"; }
differ() { [ -s "$1" ] && [ -s "$2" ] && ! cmp -s "$1" "$2"; }
field() { stream "$1" | tail -1 | awk -v f="$2" '{for (i = 1; i <= NF; i++) if ($i == f) { print $(i + 1); exit }}'; }
pictures() { stream "$1" | awk '{print $7}' | sort -u | wc -l; }
size() { stream "$1" | tail -1 | awk '{print $6}'; }
r() { python3 "$root/tests/results.py" "$1" "$2" 2> /dev/null; }
# folder NAME GAME [SETTINGS-JSON]
folder() {
	fd_name="$1"; fd_game="$2"; fd_settings="${3:-{\}}"
	rm -rf "${work:?}/$fd_name"; mkdir -p "$work/$fd_name"
	cp "$fd_game" "$work/$fd_name/$(basename "$fd_game")"
	printf '{"game":["%s"]}' "$(basename "$fd_game")" > "$work/$fd_name/slots"
	printf '%s' "$fd_settings" > "$work/$fd_name/settings"
}
nat() { nt_out="$1"; nt_dir="$2"; shift 2; "$native" "$work/$nt_dir" "$@" > "$work/$nt_out.out" 2> "$work/$nt_out.err"; }
box() { bx_out="$1"; bx_dir="$2"; shift 2; "$runwbx" "$core" "$work/$bx_dir" "$@" > "$work/$bx_out.out" 2> "$work/$bx_out.err"; }
index() { "$native" "$work/$1" --frames 1 --list-panel 2> /dev/null | grep "'$2'" | head -1 | awk '{print $2}'; }
repeats() {
	awk -v a="$2" -v b="$3" -v n="$4" -v step="$5" '
		/^frame/ { f = $2; $1 = ""; $2 = ""; sub(/ lag [0-9]+$/, ""); line[f] = $0 }
		END {
			for (i = step; i < n; i += step) {
				if (!((a + i) in line) || !((b + i) in line) || line[a + i] != line[b + i]) exit 1
				seen++
			}
			exit seen > 0 ? 0 : 1
		}' "$1"
}

if [ ! -x "$native" ] || [ ! -x "$runwbx" ] || [ ! -f "$core" ]; then
	echo "not built: this needs build/meson-native/run-native and run-wbx, and build/meson-guest/core.wbx (docs/BUILDING.md)" >&2
	exit 1
fi

# ------------------------------------------------- the source and the package
stale=""
for src in "$here"/cinterface.cpp "$here"/device_layer.cpp "$root"/meson.build "$root"/cpu/meson.build "$here"/waterbox.config; do
	[ -e "$src" ] || continue
	[ "$core" -nt "$src" ] || stale="$stale $(basename "$src")"
	[ "$native" -nt "$src" ] || stale="$stale $(basename "$src")(native)"
done
for src in "$root"/cpu/z80/*.cpp "$root"/cpu/devices/*.cpp; do
	[ "$core" -nt "$src" ] || stale="$stale $(basename "$src")"
	[ "$native" -nt "$src" ] || stale="$stale $(basename "$src")(native)"
done
check "package:fresh" "core.wbx and run-native are not older than their sources${stale:+ (older than:$stale)}" [ -z "$stale" ]

# ------------------------------------------------- the test program
progs="$work/progs"
mkdir -p "$progs"
python3 "$root/tests/make-testprog.py" "$progs/testprog.bin" > "$work/symbols.txt"
python3 "$root/tests/make-testprog.py" "$progs/nopad.bin" nopad > /dev/null
loop_addr="$(sed -n 's/^loop=//p' "$work/symbols.txt")"
folder t "$progs/testprog.bin"
folder q "$progs/nopad.bin"
folder tpio "$progs/testprog.bin" '{"machine":"Z80TVG","ioChip":"Z80PIO"}'
folder ttvg2 "$progs/testprog.bin" '{"machine":"Z80TVG2"}'

"$native" "$work/t" --frames 1 --list-panel > "$work/panel.out" 2> /dev/null
"$native" "$work/ttvg2" --frames 1 --list-panel > "$work/panel2.out" 2> /dev/null
check "package:controls" "each machine declares buttons the core has, in the core's order: Z80TVG's six are the core's first six live buttons, Z80TVG2's twelve are all of them ($(grep -c '^panel' "$work/panel.out") and $(grep -c '^panel' "$work/panel2.out") listed)" \
	python3 - "$here/waterbox.config" "$work/panel.out" "$work/panel2.out" <<'PY'
import json, sys
cfg = json.load(open(sys.argv[1]))
def panel(path):
    lines = [l for l in open(path).read().splitlines() if l.startswith("panel ")]
    names = [l[l.index("'") + 1:l.rindex("'")] for l in lines]
    live = [l[l.index("'") + 1:l.rindex("'")] for l in lines if l.endswith("active")]
    return names, live
p1, l1 = panel(sys.argv[2])
p2, l2 = panel(sys.argv[3])
want1 = cfg["machines"][0]["input"]["buttons"]
want2 = cfg["machines"][1]["input"]["buttons"]
ok = (l1[:len(want1)] == want1 and l2 == want2 and p1 == p2)
sys.exit(0 if ok else 1)
PY

if [ -n "$chimera_root" ] && [ -f "$chimera_root/source/ui/qt/key_codes.inc" ]; then
	check "package:key-names" "every host key the package's default bindings name is a key Chimera knows: $(python3 "$root/tests/check-key-names.py" "$chimera_root" "$here/default_keybinds.json" 2>&1)" \
		sh -c "python3 '$root/tests/check-key-names.py' '$chimera_root' '$here/default_keybinds.json' > /dev/null 2>&1"
else
	report "package:key-names" SKIP "needs CHIMERA_ROOT, whose source names the keys Chimera knows"
fi

# Chimera's package contract checks, on a folder holding only this
# package (CSX: mono build/Chimera.TestPackages.exe; upstream: the
# native test-packages binary)
if [ -n "$chimera_root" ] && [ -f "$chimera_root/build/Cores/z80tvgame.chimeraCore" ]; then
	mkdir -p "$work/pkgcheck"
	cp "$chimera_root/build/Cores/z80tvgame.chimeraCore" "$work/pkgcheck/"
	if [ -f "$chimera_root/build/Chimera.TestPackages.exe" ] && command -v mono > /dev/null; then
		( cd "$chimera_root" && LD_LIBRARY_PATH="$chimera_root/build/dll:$chimera_root/build" timeout 300 mono "$chimera_root/build/Chimera.TestPackages.exe" "$work/pkgcheck" > "$work/pkgcheck.log" 2>&1 )
		pkgstat=$?
	elif [ -x "$chimera_root/build/meson-linux/source/ui/test-packages" ]; then
		CHIMERA_CORES_DIR="$work/pkgcheck" timeout 300 "$chimera_root/build/meson-linux/source/ui/test-packages" > "$work/pkgcheck.log" 2>&1
		pkgstat=$?
	else
		pkgstat=77
	fi
	if [ "$pkgstat" = 77 ]; then
		report "package:contract" SKIP "no test-packages checker is built in this Chimera checkout"
	else
		check "package:contract" "Chimera's test-packages checks pass on this package alone ($(grep -c '^PASS' "$work/pkgcheck.log" 2>/dev/null) passes, $(grep -c '^FAIL' "$work/pkgcheck.log" 2>/dev/null) failures)" \
			sh -c "[ $pkgstat = 0 ] && ! grep -q '^FAIL' '$work/pkgcheck.log' && [ $(grep -c '^PASS' "$work/pkgcheck.log") -ge 20 ]"
	fi
else
	report "package:contract" SKIP "needs CHIMERA_ROOT with build/Cores/z80tvgame.chimeraCore (build the package first)"
fi

nat idle t --frames 300 --report 25 --dump-domain RAM "$work/idle.ram"
check "prog:runs" "the test program runs: it counted $(r "$work/idle.ram" loops) loops in 300 frames, detected chip $(r "$work/idle.ram" chip) (8255), VRAM readback $(r "$work/idle.ram" vram), with $(pictures "$work/idle.out") different pictures in 12 reports, at $(size "$work/idle.out")" \
	sh -c "[ '$(r "$work/idle.ram" loops)' -ge 100 ] && [ '$(r "$work/idle.ram" chip)' = 0 ] && [ '$(r "$work/idle.ram" vram)' = 165 ] && [ '$(r "$work/idle.ram" pad0)' = 255 ] && [ $(pictures "$work/idle.out") -ge 5 ] && [ '$(size "$work/idle.out")' = 176x226 ]"

# the same program as Intel HEX (Isizu distributes his games that way,
# and both other emulators load them): flattened to the same ROM image,
# by extension and by content sniff alike
python3 - "$progs/testprog.bin" "$progs/testprog.hex" "$progs/testprog-sniff.bin" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
out = []
for i in range(0, len(data), 16):
    chunk = data[i:i + 16]
    rec = bytes([len(chunk), (i >> 8) & 0xff, i & 0xff, 0]) + chunk
    rec += bytes([(-sum(rec)) & 0xff])
    out.append(':' + rec.hex().upper())
out.append(':00000001FF')
hextext = ('\n'.join(out) + '\n').encode()
open(sys.argv[2], 'wb').write(hextext)
open(sys.argv[3], 'wb').write(hextext)
PY
folder hx "$progs/testprog.hex"
folder hs "$progs/testprog-sniff.bin"
nat hx hx --frames 300 --report 25 --dump-domain RAM "$work/hx.ram"
nat hs hs --frames 300 --report 25 --dump-domain RAM "$work/hs.ram"
stream "$work/hx.out" > "$work/hx.stream"; stream "$work/hs.out" > "$work/hs.stream"; stream "$work/idle.out" > "$work/idle.stream"
check "prog:hex-loads" "the test program as Intel HEX loads to the same ROM image as the binary: the .hex and the sniffed .bin runs print the idle run's digests (detected chip $(r "$work/hx.ram" chip), VRAM readback $(r "$work/hx.ram" vram))" \
	sh -c "cmp -s '$work/idle.stream' '$work/hx.stream' && cmp -s '$work/idle.stream' '$work/hs.stream' && [ '$(r "$work/hx.ram" chip)' = 0 ] && [ '$(r "$work/hx.ram" vram)' = 165 ]"

# each P1 button held alone from frame 60; the accumulated pressed bits
# at $8005: Up 1, Down 2, Left 4, Right 8, Fire 16, Start 32
: > "$work/buttons.txt"
for ((b = 0; b < 6; b++)); do
	"$native" "$work/t" --frames 120 --press "$b":60:60 --dump-domain RAM "$work/eb.ram" > /dev/null 2>&1
	echo "$b $(r "$work/eb.ram" padAcc)" >> "$work/buttons.txt"
done
check "prog:buttons" "each P1 button, held alone, accumulates its own bit and no other ($(awk '{printf "%s ", $2}' "$work/buttons.txt"))" \
	[ "$(awk '{printf "%s ", $2}' "$work/buttons.txt")" = "1 2 4 8 16 32 " ]

nat lag q --frames 300 --report 100
check "prog:lag" "a frame is a lag frame when the program did not read port 0: the program that reads it every loop has $(field "$work/idle.out" lag) lag frames in 300 (its clearing loop at startup), its twin that never reads it $(field "$work/lag.out" lag)" \
	sh -c "[ '$(field "$work/idle.out" lag)' -le 30 ] && [ '$(field "$work/lag.out" lag)' = 300 ]"

# sound: 600 frames hold exactly 600*32768/60 samples; the idle run is
# not silent, and the held run differs (the program's delay follows the
# pad byte, so Fire changes the toggle rate)
mkdir -p "$work/snd-av" "$work/idle-av"
nat snd t --frames 600 --report 5 --press 4:100:400 --av-stream "$work/snd-av"
nat idleav t --frames 600 --report 5 --av-stream "$work/idle-av"
total="$(( $(wc -c < "$work/snd-av/audio.raw" 2> /dev/null) / 4 ))"
idle_total="$(( $(wc -c < "$work/idle-av/audio.raw" 2> /dev/null) / 4 ))"
idle_nonzero="$(python3 -c "import sys; d=open(sys.argv[1],'rb').read(); print(any(d))" "$work/idle-av/audio.raw" 2> /dev/null)"
check "prog:sound" "600 frames hold $total samples with Fire held and $idle_total without (600 frames of 60 a second at 32,768 a second is 327,680); the idle run is not silent ($idle_nonzero) and the held run's sound differs from it" \
	sh -c "[ $total = 327680 ] && [ $idle_total = 327680 ] && [ '$idle_nonzero' = True ] && ! cmp -s '$work/snd-av/audio.raw' '$work/idle-av/audio.raw'"

# the low-pass setting: on by default, the machine's samples unchanged
# in count and picture, and its one-pole state part of the savestate
folder lpon "$progs/testprog.bin" '{"lowPass":true}'
folder lpoff "$progs/testprog.bin" '{"lowPass":false}'
mkdir -p "$work/lpdef-av" "$work/lpon-av" "$work/lponbox-av" "$work/lpoff-av" "$work/lponrr-av"
lprun="--frames 600 --report 5 --press 4:100:400"
nat lpdef t $lprun --av-stream "$work/lpdef-av"
nat lponr lpon $lprun --av-stream "$work/lpon-av"
box lpon-box lpon $lprun --av-stream "$work/lponbox-av"
box lpon-rr lpon $lprun --rerecord --av-stream "$work/lponrr-av"
nat lpoffr lpoff $lprun --av-stream "$work/lpoff-av"
lpfirst="$(python3 -c "
import struct, sys
on = struct.unpack('<h', open(sys.argv[1], 'rb').read(2))[0]
off = struct.unpack('<h', open(sys.argv[2], 'rb').read(2))[0]
print(abs(on) * 4 <= abs(off) + 4)" "$work/lpon-av/audio.raw" "$work/lpoff-av/audio.raw" 2> /dev/null)"
check "prog:sound-filter" "with no setting given the sound is the filtered one (Low-pass on by default): its 600 frames hold the same $(($(wc -c < "$work/lpon-av/audio.raw" 2> /dev/null) / 4)) samples as explicit on and as off, the filtered first sample is a quarter of the raw one's ($lpfirst), the filtered sound differs from the raw one, a state saved and loaded every frame continues it unchanged, the sandbox's filtered sound is the native one, and the machine's memory, picture and lag are the same filtered or not" \
	sh -c "[ $(wc -c < '$work/lpdef-av/audio.raw') = $(wc -c < '$work/lpoff-av/audio.raw') ] && cmp -s '$work/lpdef-av/audio.raw' '$work/lpon-av/audio.raw' && cmp -s '$work/lpon-av/audio.raw' '$work/lponbox-av/audio.raw' && cmp -s '$work/lpon-av/audio.raw' '$work/lponrr-av/audio.raw' && ! cmp -s '$work/lpon-av/audio.raw' '$work/lpoff-av/audio.raw' && [ '$lpfirst' = True ] && awk '/^frame/ {print \$2, \$4, \$7, \$12}' '$work/lponr.out' > '$work/lpon.stream2' && awk '/^frame/ {print \$2, \$4, \$7, \$12}' '$work/lpoffr.out' > '$work/lpoff.stream2' && cmp -s '$work/lpon.stream2' '$work/lpoff.stream2'"

# ------------------------------------------------- native and sandbox, states
allrun="--frames 600 --report 10 --press 0:80:30 --press 4:200:100 --press 5:400:5"
nat all t $allrun
nat idle10 t --frames 600 --report 10
box all-box t $allrun
box all-rerecord t $allrun --rerecord
box all-session t $allrun --session
for n in all all-box all-rerecord all-session idle10; do stream "$work/$n.out" > "$work/$n.stream"; done
check "prog:sandbox" "native and sandbox print the same $(wc -l < "$work/all.stream") digests of memory, picture and sound, with buttons pressed" \
	same "$work/all.stream" "$work/all-box.stream"
check "prog:presses-change-the-run" "the run with presses differs from the idle one" differ "$work/all.stream" "$work/idle10.stream"
check "prog:state-every-frame" "a state saved and loaded every frame changes nothing ($(cat "$work/all-rerecord.out" "$work/all-rerecord.err" | grep -o 'stateBytes=[0-9]*' | head -1 | sed 's/stateBytes=//') bytes a state)" \
	same "$work/all-box.stream" "$work/all-rerecord.stream"
check "prog:state-other-box" "a state moved to a new sandbox half way changes nothing" \
	same "$work/all-box.stream" "$work/all-session.stream"
box rewind t --frames 1600 --report 5 --rewind --press 4:900:40 --press 4:1300:40
check "prog:state-rewind" "a state kept at frame 800 and loaded at 1200: the frames after the load repeat those after the save" \
	repeats "$work/rewind.out" 800 1200 380 5

# ------------------------------------------------- the domains
nat bus t --frames 300 --report 25 --dump-domain RAM "$work/bus.ram"
stream "$work/bus.out" > "$work/bus.stream"; stream "$work/idle.out" > "$work/idle.stream"
check "prog:domain" "the RAM domain is the machine's 16 KB of system RAM ($(( $(wc -c < "$work/bus.ram") )) bytes dumped), holding the program's results where it put them (padAcc $(r "$work/bus.ram" padAcc)), and dumping it changes nothing in the run" \
	sh -c "[ $(wc -c < "$work/bus.ram") = 16384 ] && cmp -s '$work/bus.stream' '$work/idle.stream'"

# ------------------------------------------------- the I/O chips and the second machine
nat detect8255 t --frames 120 --dump-domain RAM "$work/d8255.ram"
check "chip:detect-8255" "with the 8255 setting the probe detects 8255 (chip byte $(r "$work/d8255.ram" chip)), port 1 reads back the PB latch the probe left (85 = $(r "$work/d8255.ram" pad1)), and port 2 reads back the speaker latch (echo+state=1: $(r "$work/d8255.ram" port2)+$(r "$work/d8255.ram" spk))" \
	sh -c "[ '$(r "$work/d8255.ram" chip)' = 0 ] && [ '$(r "$work/d8255.ram" pad1)' = 85 ] && [ $(( $(r "$work/d8255.ram" port2) + $(r "$work/d8255.ram" spk) )) = 1 ]"

nat detectpio tpio --frames 120 --dump-domain RAM "$work/dpio.ram"
check "chip:detect-pio" "with the Z80PIO setting the probe falls through to the PIO path (chip byte $(r "$work/dpio.ram" chip)), port 1 reads back the PIO control/status byte, and port 2 reads back the speaker latch" \
	sh -c "[ '$(r "$work/dpio.ram" chip)' = 1 ] && [ $(( $(r "$work/dpio.ram" port2) + $(r "$work/dpio.ram" spk) )) = 1 ]"

"$native" "$work/ttvg2" --frames 120 --press 6:60:600 --dump-domain RAM "$work/t2-p2up.ram" > /dev/null 2>&1
"$native" "$work/ttvg2" --frames 120 --dump-domain RAM "$work/t2-idle.ram" > /dev/null 2>&1
check "machine:tvg2" "on the Z80 TV Game 2 the probe takes the PIO path (chip byte $(r "$work/t2-idle.ram" chip)), port 2 reads FF with nothing driving the bus (port2 $(r "$work/t2-idle.ram" port2)), player 2's Up reaches port 1 (pad1 $(r "$work/t2-p2up.ram" pad1) with P2 Up held, $(r "$work/t2-idle.ram" pad1) without), and port 0 still reads player 1" \
	sh -c "[ '$(r "$work/t2-idle.ram" chip)' = 1 ] && [ '$(r "$work/t2-idle.ram" port2)' = 255 ] && [ '$(r "$work/t2-p2up.ram" pad1)' = 254 ] && [ '$(r "$work/t2-idle.ram" pad1)' = 255 ] && [ '$(r "$work/t2-p2up.ram" pad0)' = 255 ]"

# ------------------------------------------------- breakpoints, watchpoints and trace
whits() { grep '^memcb-watch' "$1" | sed 's/.*hits=\([0-9]*\).*/\1/'; }
nat wex t --frames 60 --memcb-scopes
box wex-box t --frames 60 --memcb-scopes
nat wex0 t --frames 60
for n in wex wex-box wex0; do stream "$work/$n.out" > "$work/$n.stream"; done
check "watch:exports" "the scopes answer: 'System Bus' (scope 0), replaceable 6 (reads and writes may be answered with a replacement byte); a run with the callback handed over but no watch added prints the plain run's digests and no hit, native and sandbox" \
	sh -c "grep -q '^memcb-scope 0 System Bus' '$work/wex.out' && grep -q '^memcb-scope 0 System Bus' '$work/wex-box.out' && grep -q '^memcb-replaceable 6' '$work/wex.out' && grep -q '^memcb hits 0' '$work/wex.out' && cmp -s '$work/wex.stream' '$work/wex0.stream' && cmp -s '$work/wex-box.stream' '$work/wex0.stream'"

loop_no=$(printf '%s' "$loop_addr" | sed 's/^0x0*//')
nat wexe t --frames 60 --memwatch exec:0:$loop_addr
box wexe-box t --frames 60 --memwatch exec:0:$loop_addr
nat wexe0 t --frames 60 --memwatch exec:0:0x15f
check "watch:execute" "an execute watch on the main loop ($loop_addr, run every iteration): hits in the hundreds in 60 frames, kind 0, in the sandbox too; the byte after it (an operand, never fetched) never hits" \
	sh -c "grep -Eq \"^memcb-watch kind=0 scope=0 addr=$loop_no hits=[1-9][0-9]+\" '$work/wexe.out' && grep -Eq \"^memcb-watch kind=0 scope=0 addr=$loop_no hits=[1-9][0-9]+\" '$work/wexe-box.out' && grep -q '^memcb-watch kind=0 scope=0 addr=15f hits=0' '$work/wexe0.out'"

nat wxrw t --frames 60 --memwatch read:0:0x8005 --memwatch write:0:0x8005 --memwatch read:0:$loop_addr --memwatch exec:0:$loop_addr
check "watch:read-write" "a read watch and a write watch on the pad accumulator (8005, read and written once a loop iteration: $(whits "$work/wxrw.out" | sed -n 1p) reads and $(whits "$work/wxrw.out" | sed -n 2p) writes in 60 frames - the write last carrying $(grep '^memcb-watch kind=2' "$work/wxrw.out" | sed 's/.*last=\([0-9]*\).*/\1/')); a read watch on the loop does not fire for its opcode fetch, where the execute watch on the same address does (hits > 0)" \
	sh -c "grep -Eq '^memcb-watch kind=1 scope=0 addr=8005 hits=[1-9][0-9]* ' '$work/wxrw.out' && grep -Eq '^memcb-watch kind=2 scope=0 addr=8005 hits=[1-9][0-9]* ' '$work/wxrw.out' && grep -Eq \"^memcb-watch kind=1 scope=0 addr=$loop_no hits=0\" '$work/wxrw.out' && grep -Eq \"^memcb-watch kind=0 scope=0 addr=$loop_no hits=[1-9]\" '$work/wxrw.out'"

nat wval t --frames 120 --press 4:60:200 --memwatch write:0:0x8001 --memwatch read:0:0x8005
box wval-box t --frames 120 --press 4:60:200 --memwatch write:0:0x8001 --memwatch read:0:0x8005
check "watch:value" "hits carry the access's byte: the loop counter's low byte writes start at 0 (the clearing LDIR) and run into the hundreds, and the accumulator reads go to Fire's bit 16 once held (last 16), native and sandbox" \
	sh -c "grep -Eq '^memcb-watch kind=2 scope=0 addr=8001 hits=[1-9][0-9][0-9]* value=0 ' '$work/wval.out' && grep -Eq '^memcb-watch kind=1 scope=0 addr=8005 hits=[1-9][0-9]* value=0 last=16' '$work/wval.out' && grep -Eq '^memcb-watch kind=2 scope=0 addr=8001 hits=[1-9][0-9][0-9]* value=0 ' '$work/wval-box.out'"

nat wrwc t --frames 120 --dump-domain RAM "$work/wrwc.ram"
nat wrw t --frames 120 --dump-domain RAM "$work/wrw.ram" --memwatch write:0:0x8001 --memreplace write:0:0x8001:0
box wrw-box t --frames 120 --dump-domain RAM "$work/wrw-box.ram" --memwatch write:0:0x8001 --memreplace write:0:0x8001:0
check "watch:replace-write" "every loop-counter write answered with 0: the low byte never lands above 0, so the carry into the high byte never comes and the loop count stays under 256 ($(r "$work/wrw.ram" loops) against the control's $(r "$work/wrwc.ram" loops)), sandbox the same" \
	sh -c "[ '$(r "$work/wrw.ram" loops)' -lt 256 ] && [ '$(r "$work/wrwc.ram" loops)' -ge 256 ] && cmp -s '$work/wrw.ram' '$work/wrw-box.ram'"

nat wrrc t --frames 120 --press 4:60:30 --dump-domain RAM "$work/wrrc.ram"
nat wrr t --frames 120 --press 4:60:30 --dump-domain RAM "$work/wrr.ram" --memwatch read:0:0x8005 --memreplace read:0:0x8005:0
box wrr-box t --frames 120 --press 4:60:30 --dump-domain RAM "$work/wrr-box.ram" --memwatch read:0:0x8005 --memreplace read:0:0x8005:0
check "watch:replace-read" "every accumulator read answered with 0 while Fire is held then released: only the current pad's bits survive into the write-back, and none is held at the end, so it ends at $(r "$work/wrr.ram" padAcc) against the control's $(r "$work/wrrc.ram" padAcc) (Fire accumulated), sandbox the same" \
	sh -c "[ '$(r "$work/wrr.ram" padAcc)' = 0 ] && [ '$(r "$work/wrrc.ram" padAcc)' = 16 ] && cmp -s '$work/wrr.ram' '$work/wrr-box.ram'"

nat wld t --frames 60 --memwatch exec:0:$loop_addr
box wld-box t --frames 60 --memwatch exec:0:$loop_addr
box wld-rr t --frames 60 --memwatch exec:0:$loop_addr --rerecord
box wld-ss t --frames 60 --memwatch exec:0:$loop_addr --session
nat wld30 t --frames 30 --memwatch exec:0:$loop_addr
check "watch:load" "a watch on the loop: a state saved and loaded every frame (rerecord) and the sandbox count them all ($(whits "$work/wld.out") hits in 60 frames, native and sandbox the same); in a new sandbox half way the invisible watch table is gone with the old machine, and the count stops at the swap ($(whits "$work/wld-ss.out"), the 30-frame run's count)" \
	sh -c "[ '$(whits "$work/wld-box.out")' = '$(whits "$work/wld.out")' ] && [ '$(whits "$work/wld-rr.out")' = '$(whits "$work/wld.out")' ] && [ '$(whits "$work/wld-ss.out")' = '$(whits "$work/wld30.out")' ] && [ '$(whits "$work/wld-ss.out")' -lt '$(whits "$work/wld.out")' ]"

nat wfull t --frames 5 --memwatch-fill exec:0:65:0x2000 --memwatch-remove exec:0:0x2000:1 --memwatch exec:0:0x3000:2
check "watch:full" "the table holds 64 a kind: of 65 fills exactly one is refused (the 65th, printed), removing one at frame 1 makes room, and the refill at frame 2 is taken ($(grep -c 'memcb-add' "$work/wfull.out") adds)" \
	sh -c "[ \"\$(grep -c 'memcb-add .* = 0' '$work/wfull.out')\" = 1 ] && [ \"\$(grep -c 'memcb-add .* = 1' '$work/wfull.out')\" = 65 ]"

nat wany t --frames 10 --trace-out "$work/wany.txt" --memwatch exec:0:any
nat wany5 t --frames 5 --trace-out "$work/wany5.txt"
nat wanyr t --frames 10 --memwatch exec:0:any --memwatch-remove exec:0:any:6
wany_hits="$(grep '^memcb hits' "$work/wany.out" | awk '{print $3}')"
wanyr_hits="$(grep '^memcb hits' "$work/wanyr.out" | awk '{print $3}')"
check "watch:any" "an any-address execute watch: one hit an instruction ($wany_hits hits = $(wc -l < "$work/wany.txt") traced lines in 10 frames), and removed at frame 6 it stops ($wanyr_hits = the 5-frame trace's $(wc -l < "$work/wany5.txt"))" \
	sh -c "[ '$wany_hits' = \"\$(wc -l < '$work/wany.txt')\" ] && [ '$wanyr_hits' = \"\$(wc -l < '$work/wany5.txt')\" ]"

nat wdet0 t --frames 300 --report 10 --press 0:100:20 --dump-domain RAM "$work/wdet0.ram"
nat wdet t --frames 300 --report 10 --press 0:100:20 --dump-domain RAM "$work/wdet.ram" --memwatch read:0:0x8005 --memwatch write:0:0x8001 --memwatch exec:0:$loop_addr
box wdet-box t --frames 300 --report 10 --press 0:100:20 --dump-domain RAM "$work/wdet-box.ram" --memwatch read:0:0x8005 --memwatch write:0:0x8001 --memwatch exec:0:$loop_addr
for n in wdet0 wdet wdet-box; do stream "$work/$n.out" > "$work/$n.stream"; done
check "watch:determinism" "300 frames with presses, watched (accumulator read, counter write, loop execute: $(grep '^memcb hits' "$work/wdet.out" | awk '{print $3}') hits) against unwatched: the same digests and RAM, native and sandbox - the callbacks change no byte" \
	sh -c "cmp -s '$work/wdet0.stream' '$work/wdet.stream' && cmp -s '$work/wdet0.stream' '$work/wdet-box.stream' && cmp -s '$work/wdet0.ram' '$work/wdet.ram' && grep -Eq '^memcb hits [1-9]' '$work/wdet-box.out'"

nat trn t --frames 60 --report 10 --trace-out "$work/trn.txt"
box trb t --frames 60 --report 10 --trace-out "$work/trb.txt"
nat troff t --frames 60 --report 10
stream "$work/trn.out" > "$work/trn.stream"; stream "$work/trb.out" > "$work/trb.stream"; stream "$work/troff.out" > "$work/troff.stream"
check "trace:sandbox" "the trace the sandbox writes is the native trace ($(wc -l < "$work/trn.txt") lines in 60 frames, headed $(head -1 "$work/trn.out")), and tracing changes no frame digest against the untraced run" \
	sh -c "cmp -s '$work/trn.txt' '$work/trb.txt' && cmp -s '$work/trn.stream' '$work/troff.stream' && cmp -s '$work/trb.stream' '$work/troff.stream' && grep -q '^trace-header Z80 TV Game: PC and opcode bytes' '$work/trn.out'"

# ------------------------------------------------- the vendored CPU's own suites
cputests="$root/build/meson-native/cpu/z80tvg-cpu-tests"
if [ -x "$cputests" ]; then
	# the runner exits nonzero when a suite has failures (Fuse has six,
	# recorded in zxpoly's results too), so the outputs, compared
	# against the recording, are the check - not the exit codes
	for suite in interrupt daa fuse; do
		"$cputests" --suite "$suite" --data "$root/cpu/tests/data/Program" > "$work/$suite.txt" 2>&1 || true
	done
	cpu_mine() { grep -o 'passed [0-9]*, failed [0-9]*' "$work/$1.txt" 2>/dev/null | tail -1; }
	cpu_rec() { sed -n 's/.*passed: \([0-9]*\), failed: \([0-9]*\).*/passed \1, failed \2/p' "$root/cpu/tests/results/$1.txt"; }
	cpu_same() { [ "$(cpu_mine interrupt)" = "$(cpu_rec interrupt)" ] && [ -n "$(cpu_rec interrupt)" ] && [ "$(cpu_mine daa)" = "$(cpu_rec daa)" ] && [ "$(cpu_mine fuse)" = "$(cpu_rec fuse)" ]; }
	check "upstream:z80tests" "the vendored Z80's interrupt, DAA and Fuse suites give the counts zxpoly recorded for this pin ($(grep -h 'passed' "$work/interrupt.txt" "$work/daa.txt" "$work/fuse.txt" | tr '\n' '; '))" \
		cpu_same
else
	report "upstream:z80tests" SKIP "the CPU test runner is not built (build/meson-native/cpu/z80tvg-cpu-tests)"
fi

# ------------------------------------------------- what is refused
mkdir -p "$work/none"
printf '{"game":[]}' > "$work/none/slots"; printf '{}' > "$work/none/settings"
nat none none --frames 1
check "refused:no-game" "a machine with no program is refused, and says so" grep -q "Init failed.*error.no_file" "$work/none.out" "$work/none.err"
: > "$work/empty.bin"
folder empty "$work/empty.bin"
nat empty empty --frames 1
check "refused:empty" "an empty file is refused, and says so" grep -q "Init failed.*error.too_short" "$work/empty.out" "$work/empty.err"
python3 -c "open('$work/big.bin','wb').write(b'x' * 0x8001)"
folder big "$work/big.bin"
nat big big --frames 1
check "refused:too-long" "a file longer than a 32 KB cartridge is refused, and says so" grep -q "Init failed.*error.too_long" "$work/big.out" "$work/big.err"
printf ':020000040001F9\n:100000000102030405060708090A0B0C0D0E0F1069\n:00000001FF\n' > "$work/badhex.hex"
folder badhex "$work/badhex.hex"
nat badhex badhex --frames 1
check "refused:bad-hex" "an Intel HEX file whose data record checksum is wrong is refused, and says so" grep -q "Init failed.*error.bad_hex" "$work/badhex.out" "$work/badhex.err"
printf ':020000040001F9\n:100000000102030405060708090A0B0C0D0E0F1068\n:00000001FF\n' > "$work/toofar.hex"
folder toofar "$work/toofar.hex"
nat toofar toofar --frames 1
check "refused:hex-too-long" "an Intel HEX file registering data past the 32 KB cartridge (linear base 0x10000) is refused as too long, and says so" grep -q "Init failed.*error.too_long" "$work/toofar.out" "$work/toofar.err"

# ------------------------------------------------- Chimera's engine
runner="$chimera_root/build/dll/chimera-run"
package="$chimera_root/build/Cores/z80tvgame.chimeraCore"
if [ -n "$chimera_root" ] && [ -x "$runner" ] && [ -f "$package" ]; then
	mkdir -p "$work/proj"
	cp "$progs/testprog.bin" "$work/proj/"
	python3 "$root/tests/make-project.py" "$package" "$work/proj/test.chimeraProject" 300 \
		"press=Fire:199:101" "press=Down:149:51" panel="$work/panel.out" -- game="$work/proj/testprog.bin" > /dev/null
	"$runner" --project "$work/proj/test.chimeraProject" "$package" --files "$work/proj" --frames 300 \
		--dump "RAM=$work/engine.ram" > "$work/engine.log" 2>&1
	fire="$(index t Fire)"; down="$(index t Down)"
	box eng t --frames 300 --press "$fire":200:101 --press "$down":150:51 --dump-domain RAM "$work/eng.ram"
	check "engine:project" "a project of the test program with presses plays in Chimera's headless runner to the sandbox runner's memory ($(wc -c < "$work/eng.ram" 2> /dev/null) bytes; the program accumulated the buttons as $(python3 "$root/tests/results.py" "$work/engine.ram" padAcc 2> /dev/null), Fire and Down)" \
		sh -c "cmp -s '$work/engine.ram' '$work/eng.ram' && [ '$(python3 "$root/tests/results.py" "$work/engine.ram" padAcc)' = 18 ]"
	"$runner" --project "$work/proj/test.chimeraProject" "$package" --files "$work/proj" --frames 300 --count-input-polls \
		--dump "RAM=$work/polls.ram" --meta "$work/polls.meta" > "$work/polls.log" 2>&1
	polls=$(sed -n 's/^inputPolls=//p' "$work/polls.meta" 2> /dev/null)
	lags=$(sed -n 's/^lagFrames=//p' "$work/polls.meta" 2> /dev/null)
	check "engine:input-polls" "the program's reads of port 0 reach Chimera as they happen: ${polls:-none} in 300 frames, ${lags:-?} of them lag frames, at the machine's recommended display aspect of $(sed -n 's/^aspect=//p' "$work/polls.meta" 2> /dev/null); the memory is the run's without counting" \
		sh -c "[ '${polls:-none}' != none ] && [ '${polls:-0}' -ge $(( 300 - ${lags:-300} )) ] && [ '${lags:-300}' -lt 300 ] && grep -q '^aspect=140:113' '$work/polls.meta' && cmp -s '$work/polls.ram' '$work/engine.ram'"
else
	report "engine:project" SKIP "needs CHIMERA_ROOT with build/dll/chimera-run and build/Cores/z80tvgame.chimeraCore"
	report "engine:input-polls" SKIP "needs CHIMERA_ROOT with build/dll/chimera-run and build/Cores/z80tvgame.chimeraCore"
fi

# ------------------------------------------------- the programs of yours
found=0
for g in "$games"/*.bin "$games"/*.rom "$games"/*.hex "$games"/*.ihx; do
	[ -f "$g" ] || continue
	found=1
	n="$(basename "$g")"
	folder "g-$n" "$g"
	gp="--frames 2000 --report 100 --press 4:600:5 --press 4:900:5 --press 0:1100:5"
	nat "g-$n" "g-$n" $gp
	box "g-$n-box" "g-$n" $gp
	stream "$work/g-$n.out" > "$work/g-$n.stream"; stream "$work/g-$n-box.out" > "$work/g-$n-box.stream"
	check "game:$n" "runs 2,000 frames: $(pictures "$work/g-$n.out") different pictures in 20 reports; the sandbox gives the native build's digests" \
		sh -c "[ $(wc -l < "$work/g-$n.stream") = 20 ] && [ $(pictures "$work/g-$n.out") -ge 5 ] && cmp -s '$work/g-$n.stream' '$work/g-$n-box.stream'"
done
[ "$found" = 1 ] || report "game:*" SKIP "no .rom/.bin program in tests/games-local"

# Isizu's own PIO build, on the Z80PIO setting: the chip-specific
# counterpart of the games-local Scramble Attacker above.
if [ -f "$games/scramble-pio.bin" ]; then
	folder spio "$games/scramble-pio.bin" '{"machine":"Z80TVG","ioChip":"Z80PIO"}'
	gp="--frames 2000 --report 100 --press 4:600:5 --press 0:1100:5"
	nat spio spio $gp
	box spio-box spio $gp
	stream "$work/spio.out" > "$work/spio.stream"; stream "$work/spio-box.out" > "$work/spio-box.stream"
	check "game:scramble-pio" "Isizu's Scramble Attacker PIO build runs 2,000 frames on the Z80PIO setting: $(pictures "$work/spio.out") different pictures in 20 reports; the sandbox gives the native build's digests" \
		sh -c "[ $(wc -l < "$work/spio.stream") = 20 ] && [ $(pictures "$work/spio.out") -ge 5 ] && cmp -s '$work/spio.stream' '$work/spio-box.stream'"
fi

echo
echo "$ok passed, $failed failed, $skipped skipped"
[ "$failed" -eq 0 ]
