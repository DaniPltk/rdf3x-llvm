BENCH_TMPDIR="${BENCH_TMPDIR:-$PWD/bench/tmp}"
mkdir -p "$BENCH_TMPDIR"

# Resolve a path the caller typed. Every script here cd's to the repo root
# first, so a relative argument would otherwise silently resolve against the
# repo instead of the directory the command was run from -- and the only
# symptom is "no such dataset". $CALLER_PWD is captured before that cd.
caller_path() {
  case "$1" in
    /*) printf '%s\n' "$1";;
    *)  printf '%s\n' "${CALLER_PWD:-$PWD}/$1";;
  esac
}
NOT_A_ROW='^( |>|<[A-Z]|<empty result>|Time:|IR |Runtime |JIT |Execution:|Total:|Interpreted|Done\.|$)'
strip_to_rows() {
  { grep -vE "$NOT_A_ROW" || true; } \
    | LC_ALL=C sort -T "$BENCH_TMPDIR"
}
# $2 is a file, not the output itself: see run_one in run.sh.
phase_us() { sed -n "s/^$1: *[0-9]* ms  (\([0-9]*\).*/\1/p;T;q" "$2"; }

die() { echo "error: $*" >&2; exit 1; }
