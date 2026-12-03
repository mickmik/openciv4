#!/usr/bin/env bash
# The parity bench: AI games played headless from fixed seeds (tests/parity/cases.txt), several
# at once, each turn's sync checksum compared with tests/parity/reference.txt. A change that
# should not touch the rules must leave every checksum as it was.
#   tools/parity.sh [--civ4 <Civ4>] [--build build/linux] [--jobs N] [--only <pattern>] [--mod <Mods/Name>] [--update]
# <Civ4> is the install root (the folder with Assets, Warlords, Beyond the Sword); without
# --civ4, $CIV4. --update writes the reference from this run instead of comparing. --mod plays
# the games with that mod (its own game core, if it has one): a mod that has changed nothing
# yet must give the same checksums.
#
# The reference holds numbers only (turn, checksum); the games' own output stays in
# build/parity/<case>/ and is never printed, as it can name the game's files.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
civ4="${CIV4:-}"
build="$root/build/linux"
jobs=$(nproc)
only=""
update=0
mod=""
cases="$root/tests/parity/cases.txt"
reference="$root/tests/parity/reference.txt"
while [[ $# -gt 0 ]]; do
	case "$1" in
		--civ4) civ4="$2"; shift ;;
		--build) build="$2"; shift ;;
		--jobs) jobs="$2"; shift ;;
		--only) only="$2"; shift ;;
		--mod) mod="$2"; shift ;;
		--update) update=1 ;;
		-h|--help) sed -n '2,12p' "$0"; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

exe="$build/bin/oc4core"
[[ -x "$exe" ]] || { echo "no $exe: build first (tools/setup-linux.sh --build)" >&2; exit 2; }
[[ -n "$civ4" && -d "$civ4" ]] || { echo "no game install: set CIV4 or pass --civ4" >&2; exit 2; }

out="$build/parity"
mkdir -p "$out"

# One game: build/parity/<case>/sums gets "<turn> <checksum>" lines, then "end <status>".
play() {
	local map="$1" size="$2" seed="$3" turns="$4"
	local name="$map-$size-$seed-$turns" dir="$out/$map-$size-$seed-$turns"
	rm -rf "$dir"
	mkdir -p "$dir/documents"
	local status=0
	(
		cd "$dir"
		OC4_DOCUMENTS="$dir/documents" OC4_SOUND=0 \
			"$exe" --civ4 "$civ4" ${mod:+--mod "$mod"} --turns "$turns" --map "$map" --size "$size" --seed "$seed" >"$dir/output.log" 2>&1
	) || status=$?
	# the autoplay's turn lines: turn, alive, cities, pop, units, checksum, ms
	awk '/^ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9A-F]{8} / { print $1, $6 }' "$dir/output.log" >"$dir/sums"
	if grep -q '^  stalled:' "$dir/output.log"; then
		echo "end stalled" >>"$dir/sums"
	else
		echo "end $status" >>"$dir/sums"
	fi
	echo "$name: $(($(wc -l <"$dir/sums") - 1)) turns, exit $status"
}
export -f play
export out exe civ4 mod

list=$(grep -v -e '^\s*#' -e '^\s*$' "$cases" | awk '{ print $1, $2, $3, $4 }')
[[ -n "$only" ]] && list=$(grep -E -- "$only" <<<"$list" || true)
[[ -n "$list" ]] || { echo "no case matches" >&2; exit 2; }
count=$(wc -l <<<"$list")
echo "$count games on $jobs processes ($(git -C "$root" rev-parse --short HEAD 2>/dev/null || echo '?')${mod:+, mod $mod})"
start=$SECONDS
xargs -P "$jobs" -L 1 bash -c 'play "$@"' _ <<<"$list"
echo "played in $((SECONDS - start)) s"

# Each case's lines in the reference: "<case> <turn> <checksum>", "<case> end <status>".
gathered=$(mktemp)
trap 'rm -f "$gathered"' EXIT
while read -r map size seed turns; do
	name="$map-$size-$seed-$turns"
	sed "s/^/$name /" "$out/$name/sums" >>"$gathered"
done <<<"$list"

if [[ $update -eq 1 ]]; then
	bad=$(grep -E ' end ([1-9]|stalled)' "$gathered" || true)
	if [[ -n "$bad" ]]; then
		echo "not written: games that did not end well:" >&2
		echo "$bad" >&2
		exit 1
	fi
	kept=""
	if [[ -f "$reference" ]]; then
		# the cases not played this time stay as they were
		kept=$(grep -v -e '^#' "$reference" | grep -v -F -f <(awk '{ print $1 " " }' "$gathered" | sort -u) || true)
	fi
	{
		echo "# Sync checksums per turn of tests/parity/cases.txt, written by tools/parity.sh --update."
		echo "# <map>-<size>-<seed>-<turns> <turn> <checksum>; then 'end <exit status>'."
		{ [[ -n "$kept" ]] && echo "$kept"; cat "$gathered"; } | sort -s -k1,1
	} >"$reference"
	echo "reference written: $(grep -vc '^#' "$reference") lines"
	exit 0
fi

[[ -f "$reference" ]] || { echo "no reference: run with --update on a build you trust" >&2; exit 2; }
failed=0
while read -r map size seed turns; do
	name="$map-$size-$seed-$turns"
	want=$(grep -E "^$name " "$reference" | cut -d' ' -f2- || true)
	got=$(cut -d' ' -f1- "$out/$name/sums")
	if [[ -z "$want" ]]; then
		echo "NEW      $name (not in the reference)"
		failed=1
	elif [[ "$want" == "$got" ]]; then
		echo "same     $name"
	else
		first=$(paste -d' ' <(echo "$want") <(echo "$got") |
			awk '$1 != $3 || $2 != $4 { printf "reference \"%s %s\", now \"%s %s\"", $1, $2, $3, $4; exit }')
		echo "DIFFERS  $name, first: $first"
		failed=1
	fi
done <<<"$list"
if [[ $failed -eq 0 ]]; then echo "parity: all $count games the same"; else echo "parity: FAILED"; fi
exit $failed
