#!/usr/bin/env bash
# The original game (the 32-bit Civ4BeyondSword.exe and its CvGameCoreDLL.dll, through Wine)
# against openciv4, turn by turn, from the same start. The original makes the game: it does
# not load the saves openciv4 writes, openciv4 loads its. Nothing is run on its executables:
# its checksums come from the game's own Python (tools/original-parity/parity_events.py,
# CyGame.calculateSyncChecksum), the official modding interface.
#
#   tools/original-parity.sh install --prefix <WINEPREFIX> --out <folder> [--turns 100]
#       Puts the Python in the prefix's My Games\Beyond the Sword\CustomAssets (every game
#       started in that prefix then uses it) and writes C:\oc4parity.cfg. Then start the
#       original in that prefix (through Steam: the Steam edition will not start without it)
#       and launch a new single-player game, e.g. Custom Game, Fractal, Standard, Launch. At its
#       first update the Python quick-saves (Saves\single\quick\QuickSave.CivBeyondSwordSave),
#       starts the AI autoplay as oc4core does, writes <folder>/original.sums as the turns go,
#       and ends the game after the last one.
#   tools/original-parity.sh compare --save <QuickSave> --sums <original.sums>
#       [--civ4 <Civ4>] [--build build/linux]
#       Plays the same save in openciv4 for as many turns and prints the first turn where
#       the checksums differ. The save and the logs stay in build/linux/original-parity.
#
# The game core of the original is 32-bit with x87 floating point, openciv4's is 64-bit with
# SSE2: AI evaluations that round differently make the games part sooner or later
# (gamecore/README.md). The first turn they differ is what this measures.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
usage() { sed -n '2,24p' "$0"; }
[[ $# -gt 0 ]] || { usage >&2; exit 2; }
command=$1
shift
civ4="${CIV4:-}"
build="$root/build/linux"
prefix="" out="" turns=100 save="" sums=""
while [[ $# -gt 0 ]]; do
	case "$1" in
		--civ4) civ4="$2"; shift ;;
		--build) build="$2"; shift ;;
		--prefix) prefix="$2"; shift ;;
		--out) out="$2"; shift ;;
		--turns) turns="$2"; shift ;;
		--save) save="$2"; shift ;;
		--sums) sums="$2"; shift ;;
		-h|--help) usage; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

case "$command" in
install)
	[[ -n "$prefix" && -d "$prefix/drive_c/users" ]] || { echo "no Wine prefix: pass --prefix" >&2; exit 2; }
	[[ -n "$out" ]] || { echo "pass --out <folder> for the checksums" >&2; exit 2; }
	[[ "$turns" =~ ^[0-9]+$ ]] || { echo "--turns: a number" >&2; exit 2; }
	mkdir -p "$out"
	out=$(cd "$out" && pwd)
	# the prefix's user folder: Wine names it after the Unix user
	documents="$prefix/drive_c/users/$USER/Documents"
	[[ -d "$documents" ]] || { echo "no $documents: run the game once in this prefix" >&2; exit 2; }
	entry="$documents/My Games/Beyond the Sword/CustomAssets/Python/EntryPoints"
	mkdir -p "$entry"
	cp "$root/tools/original-parity/parity_events.py" "$entry/CvEventInterface.py"
	# Wine sees the Unix root as Z:
	printf 'out=Z:%s\r\nturns=%s\r\nsave=1\r\n' "$(tr / '\\' <<<"$out/original.sums")" "$turns" \
		>"$prefix/drive_c/oc4parity.cfg"
	rm -f "$out/original.sums"
	echo "installed in $entry"
	echo "next: start the game in this prefix and launch a new single-player game;"
	echo "the checksums go to $out/original.sums, the start to Saves/single/quick/QuickSave.CivBeyondSwordSave"
	;;
compare)
	[[ -n "$civ4" && -d "$civ4/Beyond the Sword" ]] || { echo "no game install: set CIV4 or pass --civ4" >&2; exit 2; }
	[[ -x "$build/bin/oc4core" ]] || { echo "no $build/bin/oc4core: build first" >&2; exit 2; }
	[[ -f "$save" ]] || { echo "no save: pass --save" >&2; exit 2; }
	[[ -f "$sums" ]] || { echo "no checksums: pass --sums" >&2; exit 2; }
	work="$build/original-parity"
	mkdir -p "$work/documents"
	# the Python on Windows writes CRLF lines
	tr -d '\r' <"$sums" >"$work/original.sums"
	grep -q '^end ' "$work/original.sums" || echo "warning: the original's game did not finish" >&2
	grep '^[0-9]' "$work/original.sums" >"$work/original.turns" || true
	n=$(wc -l <"$work/original.turns")
	[[ $n -gt 0 ]] || { echo "no turn in $sums" >&2; exit 1; }
	cp "$save" "$work/start.CivBeyondSwordSave"
	OC4_DOCUMENTS="$work/documents" OC4_SOUND=0 "$build/bin/oc4core" --civ4 "$civ4" \
		--load "$work/start.CivBeyondSwordSave" --turns "$n" >"$work/oc4.log" 2>&1 ||
		{ echo "oc4core failed (see $work/oc4.log)" >&2; exit 1; }
	awk '/^ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9A-F]{8} / { print $1, $6 }' "$work/oc4.log" >"$work/oc4.sums"
	# "same <n>", then "<turn> <openciv4> <original>" at the first difference
	read -r _ same diff < <(paste -d' ' "$work/oc4.sums" "$work/original.turns" | awk '
		$1 != $3 || $2 != $4 { d = $3 " " $2 " " $4; exit }
		{ n++ }
		END { print "same", n + 0, d }')
	played=$(wc -l <"$work/oc4.sums")
	if [[ -n "$diff" ]]; then
		read -r turn mine theirs <<<"$diff"
		echo "the same for $same turns; first difference at turn $turn: openciv4 $mine, original $theirs"
		exit 1
	elif [[ $played -ne $n ]]; then
		echo "the same for $same turns; openciv4 played $played turns, the original $n"
		exit 1
	fi
	echo "the same for all $same turns"
	;;
*)
	usage >&2
	exit 2
	;;
esac
