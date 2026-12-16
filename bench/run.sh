#!/usr/bin/env bash
set -euo pipefail
CALLER_PWD="$PWD"
cd "$(dirname "$0")/.."
source bench/lib.sh

SUITE=""; DB=""; PASSES=9; OUT=""; CPU=0; MODE=warm; TIMEOUT=600
ENGINES="compiled,interpreted"; QUERIES=""

usage() {
  cat <<USAGE
usage: bench/run.sh --suite NAME --db DIR [options]

  --suite NAME     yago | librarything | barton | uniprot | billion
  --db DIR         database directory built by bench/build-db.sh
  --queries LIST   comma-separated query names (default: all in the suite)
  --engines LIST   compiled,interpreted            (default: both)
  --passes N       repetitions                     (default: 9)
  --mode M         warm = one untimed warmup per query/engine, then measure
                          (default; measures query processing on cached data)
                   cold = evict the database from the page cache before every
                          single run, so each measurement includes reading it
                          off disk (no root needed)
                   both = a full warm phase followed by a full cold phase, into
                          one CSV, so the two are directly comparable
  --cpu N          pin to this core                (default: 0)
  --timeout SEC    per-run timeout                 (default: 600)
  --out FILE       CSV output (default: bench/results/<suite>-<db>-<mode>.csv)
USAGE
  exit 1
}
while [ $# -gt 0 ]; do
  case "$1" in
    --suite) SUITE=$2; shift 2;;   --db) DB=$2; shift 2;;
    --queries) QUERIES=$2; shift 2;; --engines) ENGINES=$2; shift 2;;
    --passes) PASSES=$2; shift 2;; --mode) MODE=$2; shift 2;;
    --cpu) CPU=$2; shift 2;;       --timeout) TIMEOUT=$2; shift 2;;
    --out) OUT=$2; shift 2;;       *) usage;;
  esac
done
[ -n "$SUITE" ] && [ -n "$DB" ] || usage
DB=$(caller_path "$DB")
# Written as an if, not `[ -n "$OUT" ] && ...`: under `set -e` that compound
# returns 1 when OUT is empty and kills the script before it starts.
if [ -n "$OUT" ]; then OUT=$(caller_path "$OUT"); fi
[ -d "$DB" ] || [ -f "$DB" ] || die "no such database: $DB"
EXT=""
if [ -d "tools/rdf3xcompiler/benchmark/$SUITE/fixed" ]; then
  QDIR="tools/rdf3xcompiler/benchmark/$SUITE/fixed"; EXT=".txt"
elif [ -d "tools/rdf3xcompiler/benchmark/$SUITE" ]; then
  QDIR="tools/rdf3xcompiler/benchmark/$SUITE"; EXT=".txt"
elif [ -d "test/queries/$SUITE" ]; then
  QDIR="test/queries/$SUITE"
else
  die "no such suite: $SUITE"
fi
case "$MODE" in
  warm) PHASES="warm";;
  cold) PHASES="cold";;
  both) PHASES="warm cold";;
  *) die "unknown mode: $MODE (warm | cold | both)";;
esac
case " $PHASES " in *" cold "*)
  # No root needed: the cache is dropped per-file with posix_fadvise, see
  # drop_page_cache below.
  command -v python3 >/dev/null || die "--mode $MODE needs python3 (bench/drop-cache.py)"
  [ -f bench/drop-cache.py ] || die "missing bench/drop-cache.py"
esac

if [ -z "$QUERIES" ]; then
  QUERIES=$(ls "$QDIR" | sed "s/\\$EXT\$//" | grep -E '^(q[0-9]+|[abc][0-9])$' | sort -V | tr '\n' ',' | sed 's/,$//')
fi
[ -n "$OUT" ] || { mkdir -p bench/results; OUT="bench/results/${SUITE}-$(basename "$DB")-${MODE}.csv"; }
mkdir -p "$(dirname "$OUT")"

export RDF3X_RUNTIME_BC="${RDF3X_RUNTIME_BC:-$PWD/bin/RuntimeHelper.bc}"
[ -f "$RDF3X_RUNTIME_BC" ] || die "missing bitcode: $RDF3X_RUNTIME_BC (run make)"

echo "suite=$SUITE db=$DB mode=$MODE passes=$PASSES cpu=$CPU"
echo "queries: $QUERIES"
echo "engines: $ENGINES"
echo "output:  $OUT"
echo

echo "benchmark,database,mode,query,engine,pass,ir_gen_us,linking_us,ir_opt_us,jit_us,exec_us,total_us,rows,status" > "$OUT"

OUTFILE="$BENCH_TMPDIR/run.$$.out"
trap 'rm -f "$OUTFILE"' EXIT
run_one() { # engine, queryfile -> $OUTFILE
  local engine=$1 qf=$2
  case "$engine" in
    compiled)    timeout "$TIMEOUT" taskset -c "$CPU" ./bin/rdf3xcompiler "$DB" "$qf" 2>/dev/null;;
    interpreted) timeout "$TIMEOUT" taskset -c "$CPU" ./bin/rdf3xquery    "$DB" "$qf" 2>/dev/null;;
    *) die "unknown engine: $engine";;
  esac > "$OUTFILE"
}

# Evict the database from the page cache between runs.
#
# posix_fadvise(POSIX_FADV_DONTNEED) on the database, not
# `echo 3 > /proc/sys/vm/drop_caches`: it needs no root, and it is the more
# accurate instrument anyway. drop_caches empties the whole system cache, so the
# next run also reloads the binaries and the LLVM libraries -- hundreds of
# milliseconds of process startup that have nothing to do with the query.
# Evicting just the database gives a cold database and a warm process, which is
# the thing being measured.
#
# Verified rather than assumed: reading db_watdiv takes ~110ms warm and ~320ms
# after a drop, and ~90ms warm again.
drop_page_cache() {
  python3 bench/drop-cache.py "$DB" || die "could not evict $DB from the page cache"
}

IFS=',' read -ra QLIST <<< "$QUERIES"
IFS=',' read -ra ELIST <<< "$ENGINES"

run_phase() { # phase: warm | cold
  local phase=$1 pass q e rows t

  if [ "$phase" = warm ]; then
    echo "warming up..."
    for q in "${QLIST[@]}"; do for e in "${ELIST[@]}"; do
      run_one "$e" "$QDIR/$q$EXT" 2>/dev/null || true
    done; done
  fi

  for pass in $(seq 1 "$PASSES"); do
    printf "%s pass %d/%d: " "$phase" "$pass" "$PASSES"
    for q in "${QLIST[@]}"; do
      for e in "${ELIST[@]}"; do
        [ "$phase" = cold ] && drop_page_cache
        run_one "$e" "$QDIR/$q$EXT" || true
        if [ ! -s "$OUTFILE" ]; then
          echo "$SUITE,$(basename "$DB"),$phase,$q,$e,$pass,,,,,,,,TIMEOUT_OR_CRASH" >> "$OUT"
          printf "!"; continue
        fi
        # A count needs no sort, and sorting gigabytes of rows would dominate.
        rows=$(grep -cvE "$NOT_A_ROW" "$OUTFILE" || true)
        if ! grep -qE '^(Total:|Time:)' "$OUTFILE"; then
          echo "$SUITE,$(basename "$DB"),$phase,$q,$e,$pass,,,,,,,$rows,SHORT_CIRCUIT" >> "$OUT"
          printf "o"; continue
        fi
        if [ "$e" = compiled ]; then
          echo "$SUITE,$(basename "$DB"),$phase,$q,$e,$pass,$(phase_us 'IR generation' "$OUTFILE"),$(phase_us 'Runtime linking' "$OUTFILE"),$(phase_us 'IR optimization' "$OUTFILE"),$(phase_us 'JIT compilation' "$OUTFILE"),$(phase_us 'Execution' "$OUTFILE"),$(phase_us 'Total' "$OUTFILE"),$rows,ok" >> "$OUT"
        else
          t=$(sed -n 's/^Time: *[0-9]* ms  (\([0-9]*\).*/\1/p' "$OUTFILE" | head -1)
          echo "$SUITE,$(basename "$DB"),$phase,$q,$e,$pass,,,,,$t,$t,$rows,ok" >> "$OUT"
        fi
        printf "."
      done
    done
    echo
  done
}

for phase in $PHASES; do run_phase "$phase"; done
echo
echo "wrote $OUT ($(( $(wc -l < "$OUT") - 1 )) rows)"
echo "analyse with: bench/report.py $OUT"
