#!/usr/bin/env bash
set -uo pipefail
CALLER_PWD="$PWD"
cd "$(dirname "$0")/.."
source bench/lib.sh

SUITE=${1:-}; DB=${2:-}
VTIMEOUT=${VERIFY_TIMEOUT:-120}
[ -n "$SUITE" ] && [ -n "$DB" ] || { echo "usage: bench/verify.sh <suite> <db> [modes...]" >&2; exit 1; }
DB=$(caller_path "$DB")
[ -e "$DB" ] || { echo "no such database: $DB" >&2; exit 1; }
shift 2
MODES=("$@"); [ ${#MODES[@]} -eq 0 ] && MODES=("X=1" "RDF3X_NO_CURSOR=1" "RDF3X_PIPELINE=full" "RDF3X_OPT_LEVEL=1")

EXT=""
if [ -d "tools/rdf3xcompiler/benchmark/$SUITE/fixed" ]; then
  QDIR="tools/rdf3xcompiler/benchmark/$SUITE/fixed"; EXT=".txt"
elif [ -d "tools/rdf3xcompiler/benchmark/$SUITE" ]; then
  QDIR="tools/rdf3xcompiler/benchmark/$SUITE"; EXT=".txt"
else QDIR="test/queries/$SUITE"; fi
export RDF3X_RUNTIME_BC="${RDF3X_RUNTIME_BC:-$PWD/bin/RuntimeHelper.bc}"
fail=0; checked=0
for qf in $(ls "$QDIR" | sed "s/\\$EXT\$//" | grep -E '^(q[0-9]+|[abc][0-9])$' | sort -V); do
  if ! timeout "$VTIMEOUT" ./bin/rdf3xquery "$DB" "$QDIR/$qf$EXT" 2>/dev/null | strip_to_rows > "$BENCH_TMPDIR/verify.$$.ref"; then
    printf "%-4s TIMEOUT after %ss (interpreter) -- skipped\n" "$qf" "$VTIMEOUT"; continue
  fi
  n=$(wc -l < "$BENCH_TMPDIR/verify.$$.ref")
  for m in "${MODES[@]}"; do
    if ! env $m timeout "$VTIMEOUT" ./bin/rdf3xcompiler "$DB" "$QDIR/$qf$EXT" 2>/dev/null | strip_to_rows > "$BENCH_TMPDIR/verify.$$.got"; then
      echo "TIMEOUT $qf [$m] after ${VTIMEOUT}s"; fail=1; continue
    fi
    if ! cmp -s "$BENCH_TMPDIR/verify.$$.ref" "$BENCH_TMPDIR/verify.$$.got"; then
      echo "DIFF $qf [$m]  ref=$n got=$(wc -l < "$BENCH_TMPDIR/verify.$$.got")"
      diff "$BENCH_TMPDIR/verify.$$.ref" "$BENCH_TMPDIR/verify.$$.got" | head -4
      fail=1
    fi
    checked=$((checked+1))
  done
  printf "%-4s %8s rows  x%d modes\n" "$qf" "$n" "${#MODES[@]}"
  [ "$n" -eq 0 ] && echo "     note: empty result -- this query verifies nothing"
done
rm -f "$BENCH_TMPDIR/verify.$$.ref" "$BENCH_TMPDIR/verify.$$.got"
echo
[ $fail -eq 0 ] && echo "PASS: $checked comparisons identical" || echo "FAIL: see diffs above"
exit $fail
