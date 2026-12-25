#!/bin/bash
# The band's tests, from h1's: the app in the simulator (with and without the second core), then the core alone.
# The core is compiled once per kind, two at a time; then four tests run at once. Logs: band/build/tests/NAME.log.
# `run_tests.sh core` skips the simulator; `run_tests.sh eggs song` runs those only.
cd "$(dirname "$0")/.." || exit 1
export t=build/tests out=app/build/host
mkdir -p $t/san $t/opt; rm -f $t/*.log

export san="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
flags() { if [ "$1" = san ]; then echo "$san"; else echo -O2; fi; }
obj() {   # kind/name
  o=$t/$1.o; c=core/${1#*/}.c
  [ -f "$o" ] && [ -z "$(find core -newer "$o" \( -name '*.h' -o -path "$c" \) | head -1)" ] && exit 0
  # shellcheck disable=SC2046
  cc -std=c99 $(flags "${1%/*}") -ffp-contract=off -w -c "$c" -o "$o"
}

sim() {   # the simulator's scripts share files, so one after the other
  FM1B_CPU2=0 ./build.sh --host >$t/host1.txt 2>&1
  h=$(ls $out/*_host)
  $h tests/basic.txt $out
  ./build.sh --host >$t/host2.txt 2>&1
  for s in basic usbhost looppower stems; do $h "tests/$s.txt" $out; done
  python3 tools/h1_stems.py $out/stems.wav --check
  rm -f $out/export.syx; $h tests/export.txt $out
  python3 tools/h1_loop_mid.py $out/export.syx $out/export.mid >$out/export.txt
  grep "h1 loop: 51 notes, 3 tracks" $out/export.txt
}

one() {
  b=$t/$1; kind=san
  case $1 in
    sim) sim; return ;;
    echo|cores) kind=opt ;;
  esac
  if [ "$1" = lines ]; then objs=$t/san/gfx.o; else objs=$(ls $t/$kind/*.o); fi
  # shellcheck disable=SC2046,SC2086
  cc -std=c11 $(flags $kind) -ffp-contract=off -w $objs "tests/$1.c" -o "$b" -lm -lpthread
  if [ "$1" = cores ]; then
    "$b" >"$b.1" & "$b" 2 >"$b.2"; wait $!; cmp "$b.1" "$b.2"
    echo "cores: $(wc -l <"$b.1") sections, the same on one core and two"
  else "$b"; fi
}

job() {
  s=$SECONDS
  if bash -ec 'one "$1"' _ "$1" >"$t/$1.log" 2>&1; then echo "ok   $1 $((SECONDS - s)) s"
  else echo "FAIL $1: $(tail -n 3 "$t/$1.log")"; exit 1; fi
}
export -f flags obj sim one job

names=$*
[ -n "$names" ] && [ "$names" != core ] || {
  names=$(cd tests && ls ./*.c | sed 's|./||;s|\.c$||' | grep -vE '^(fuzz|cores|looper|lines)$')
  names="cores looper lines $names"   # the long ones first
  [ "${1:-}" = core ] || names="sim $names"; }
for f in $t/san/*.o $t/opt/*.o; do n=${f##*/}; [ -f "core/${n%.o}.c" ] || rm -f "$f"; done   # a file taken out of the core
for k in san opt; do for c in core/*.c; do n=${c##*/}; echo "$k/${n%.c}"; done; done |
  xargs -n 1 -P 2 bash -c 'obj "$1"' _ || { echo "The core does not compile"; exit 1; }
# shellcheck disable=SC2086
printf '%s\n' $names | xargs -n 1 -P 4 bash -c 'job "$1"' _ || { echo "Tests failed"; exit 1; }
