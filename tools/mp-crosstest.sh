#!/usr/bin/env bash
# A multiplayer game between two computers, macOS and Linux (or any two), recorded to find out
# whether they stay in sync: each side logs every frame's orders and, every 30 frames, the game's
# sync checksum (OC4_MP_LOG), and what it was built with. Compare the two folders afterwards
# with tools/mp_compare.py.
#
#   tools/mp-crosstest.sh host [--port 2056] [--humans 2] [--map Continents] [--size SMALL] [--seed 7]
#   tools/mp-crosstest.sh join <address:port>
#   common options: [--civ4 <Civ4>] [--build <build folder>] [--out <folder>] [--timeout <s>]
#                   [--seconds <s>] [--state] [--no-upnp]
#
# <Civ4> is the Beyond the Sword install root (else $CIV4; on Linux, without either, the engine
# looks in Steam). The build is build/macos on macOS and build/linux elsewhere, unless --build.
# Output goes to build/mp-test/<role>-<date>/ (never committed): env.txt, oc4core.log, mp.log.
# --state also writes the game's state at each check (OC4_MP_STATE_DIR: large, for finding what
# differs after a desync). --timeout sets OC4_MP_TIMEOUT (a silent link is gone after it; 20 s
# by default). --seconds closes the game by itself after that long (the joiner's: a host of a new
# game restarts itself from its save, without it; quit the host's window yourself). --no-upnp: the host does
# not ask the router to open the port (use it on a private network such as Tailscale).
#
# The test: both sides run the same commit (env.txt shows it), the host first, then the other
# joins. Play some turns on both sides (move units, found cities, research, end turns), then quit
# both. Then: python3 tools/mp_compare.py <host folder> <join folder>
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
role="${1:-}"
[[ "$role" == host || "$role" == join ]] || { sed -n '2,24p' "$0"; exit 2; }
shift
address=""
if [[ "$role" == join ]]; then
	address="${1:-}"
	[[ -n "$address" && "$address" != --* ]] || { echo "join needs the host's address:port" >&2; exit 2; }
	shift
fi

civ4="${CIV4:-}"
case "$(uname -s)" in Darwin) build="$root/build/macos" ;; *) build="$root/build/linux" ;; esac
out=""
port=2056
humans=2
map=Continents
size=SMALL
seed=7
timeout=""
seconds=""
state=0
noupnp=0
while [[ $# -gt 0 ]]; do
	case "$1" in
		--civ4) civ4="$2"; shift ;;
		--build) build="$2"; shift ;;
		--out) out="$2"; shift ;;
		--port) port="$2"; shift ;;
		--humans) humans="$2"; shift ;;
		--map) map="$2"; shift ;;
		--size) size="$2"; shift ;;
		--seed) seed="$2"; shift ;;
		--timeout) timeout="$2"; shift ;;
		--seconds) seconds="$2"; shift ;;
		--state) state=1 ;;
		--no-upnp) noupnp=1 ;;
		-h|--help) sed -n '2,24p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

exe="$build/bin/oc4core"
[[ -x "$exe" ]] || { echo "no $exe: build first (README; on Linux tools/setup-linux.sh --build)" >&2; exit 2; }
[[ -z "$out" ]] && out="$root/build/mp-test/$role-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
out=$(cd "$out" && pwd)

# What this side runs: a desync between two builds is often a difference here.
python=""
if [[ -f "$build/CMakeCache.txt" ]]; then
	pydir=$(sed -n 's/^OC4_PYTHON27_DIR:[A-Z]*=//p' "$build/CMakeCache.txt")
	[[ -x "$pydir/bin/python2.7" ]] && python="$pydir/bin/python2.7"
fi
{
	echo "role: $role"
	echo "commit: $(git -C "$root" rev-parse HEAD 2>/dev/null || echo unknown)$(git -C "$root" diff --quiet 2>/dev/null || echo ' (with local changes)')"
	echo "gamecore: $(git -C "$root/gamecore" rev-parse HEAD 2>/dev/null || echo unknown)"
	echo "system: $(uname -s) $(uname -m)"
	cxx=$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$build/CMakeCache.txt" 2>/dev/null)
	echo "compiler: $([[ -n "$cxx" ]] && "$cxx" --version 2>/dev/null | head -1 || echo unknown)"
	if [[ -n "$python" ]]; then
		echo "python: $("$python" -c 'import sys; print("%s, unicode %s" % (sys.version.split()[0], sys.maxunicode > 0xffff and "ucs4" or "ucs2"))' 2>&1)"
	else
		echo "python: unknown"
	fi
	echo "timeout: ${timeout:-20 (default)}"
} > "$out/env.txt"
cat "$out/env.txt"

export OC4_MP_LOG="$out/mp.log"
[[ -n "$timeout" ]] && export OC4_MP_TIMEOUT="$timeout"
[[ $noupnp -eq 1 ]] && export OC4_UPNP_LOCATION="http://127.0.0.1:9/none.xml"
if [[ $state -eq 1 ]]; then
	mkdir -p "$out/state"
	export OC4_MP_STATE_DIR="$out/state"
fi

args=()
[[ -n "$civ4" ]] && args+=(--civ4 "$civ4")
args+=(--play)
[[ -n "$seconds" ]] && args+=(--view-seconds "$seconds")
if [[ "$role" == host ]]; then
	args+=(--host "$port" --humans "$humans" --map "$map" --size "$size" --seed "$seed")
else
	args+=(--join "$address")
fi

echo "running: oc4core ${args[*]}"
echo "output: $out"
set +e
(cd "$build/bin" && "$exe" "${args[@]}") 2>&1 | tee "$out/oc4core.log" | grep --line-buffered -E "multiplayer|crash|error"
code=${PIPESTATUS[0]}
set -e
echo "exit: $code" | tee -a "$out/env.txt"
echo "frames logged: $(grep -c checksum "$out/mp.log" 2>/dev/null || echo 0) checks"
echo "now compare: python3 tools/mp_compare.py <host folder> <join folder>"
