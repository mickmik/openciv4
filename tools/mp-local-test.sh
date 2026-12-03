#!/usr/bin/env bash
# A multiplayer game of two copies on this computer (a host and a player who joins on 127.0.0.1),
# offscreen, for a mod or the game itself: both run tools/mp/autoplay.py at each check, which puts
# every human seat on AI autoplay at the same frame. Then the frames' checksums of both sides are
# compared (tools/mp_compare.py also works on the two folders).
#
#   tools/mp-local-test.sh [--civ4 <Civ4>] [--mod <Mods/Name>] [--port 2079] [--seconds 1200]
#                          [--map Continents] [--size SMALL] [--seed 7] [--slice 301] [--turns 15]
#                          [--build <build folder>] [--out <folder>]
#
# Output: build/mp-test/local-<date>/{host,join}/ (oc4core.log, mp.log, autoplay.txt).
set -uo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
civ4="${CIV4:-}" mod="" port=2079 seconds=1200 map=Continents size=SMALL seed=7 slice=301 turns=15 out=""
case "$(uname -s)" in Darwin) build="$root/build/macos" ;; *) build="$root/build/linux" ;; esac
while [[ $# -gt 0 ]]; do
	case "$1" in
		--civ4) civ4="$2"; shift ;;
		--mod) mod="$2"; shift ;;
		--port) port="$2"; shift ;;
		--seconds) seconds="$2"; shift ;;
		--map) map="$2"; shift ;;
		--size) size="$2"; shift ;;
		--seed) seed="$2"; shift ;;
		--slice) slice="$2"; shift ;;
		--turns) turns="$2"; shift ;;
		--build) build="$2"; shift ;;
		--out) out="$2"; shift ;;
		-h|--help) sed -n '2,13p' "$0"; exit 0 ;;
		*) echo "unknown option $1" >&2; exit 2 ;;
	esac
	shift
done
exe="$build/bin/oc4core"
[[ -x "$exe" ]] || { echo "no $exe: build first" >&2; exit 2; }
out="${out:-$root/build/mp-test/local-$(date +%Y%m%d-%H%M%S)}"
mkdir -p "$out/host" "$out/join"

common=(--play --view-seconds "$seconds")
[[ -n "$civ4" ]] && common=(--civ4 "$civ4" "${common[@]}")
[[ -n "$mod" ]] && common+=(--mod "$mod")
export OC4_MP_CHECK_SCRIPT="$root/tools/mp/autoplay.py" OC4_MP_AUTOPLAY_SLICE="$slice" OC4_MP_AUTOPLAY_TURNS="$turns"

cd "$build/bin" || exit 2
echo "host on port $port, then the other joins; logs in $out"
(OC4_MP_LOG="$out/host/mp.log" OC4_MP_AUTOPLAY_LOG="$out/host/autoplay.txt" OC4_UPNP_LOCATION=http://127.0.0.1:9/none.xml \
	"$exe" "${common[@]}" --host "$port" --humans 2 --map "$map" --size "$size" --seed "$seed" --screenshot "$out/host/shot.png" \
	>"$out/host/oc4core.log" 2>&1; echo "host exit $?" >>"$out/host/oc4core.log") &
for _ in $(seq 1 600); do grep -q "waiting for player" "$out/host/oc4core.log" 2>/dev/null && break; sleep 1; done
OC4_MP_LOG="$out/join/mp.log" OC4_MP_AUTOPLAY_LOG="$out/join/autoplay.txt" \
	"$exe" "${common[@]}" --join "127.0.0.1:$port" --screenshot "$out/join/shot.png" >"$out/join/oc4core.log" 2>&1
echo "join exit $?" >>"$out/join/oc4core.log"
wait

for side in host join; do
	echo "$side: $(grep -c checksum "$out/$side/mp.log" 2>/dev/null || echo 0) checks, $(grep -h 'exit' "$out/$side/oc4core.log" | tail -1)"
	grep -A8 "crash: signal" "$out/$side/oc4core.log" | head -9
done
diff <(grep -o 'frame [0-9]* .*checksum [0-9A-F]*' "$out/host/mp.log") <(grep -o 'frame [0-9]* .*checksum [0-9A-F]*' "$out/join/mp.log") \
	| grep '^[<>]' | head -4 && echo "checksums differ (see above; the side that stopped first ends earlier)" || echo "checksums: the same on both sides"
