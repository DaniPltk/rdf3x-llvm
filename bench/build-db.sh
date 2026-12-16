#!/usr/bin/env bash
set -euo pipefail
CALLER_PWD="$PWD"
cd "$(dirname "$0")/.."
source bench/lib.sh

DATA=${1:-}; DB=${2:-}
[ -n "$DATA" ] && [ -n "$DB" ] || { echo "usage: bench/build-db.sh <dataset.ttl|.n3> <dbdir>" >&2; exit 1; }
DATA=$(caller_path "$DATA"); DB=$(caller_path "$DB")
[ -f "$DATA" ] || { echo "no such dataset: $DATA" >&2; exit 1; }
if [ -e "$DB" ]; then
  echo "refusing to overwrite existing database: $DB" >&2
  echo "(delete it yourself if that is what you want)" >&2
  exit 1
fi

mkdir -p bench/logs
LOG="bench/logs/load-$(basename "$DB").log"
echo "dataset: $DATA ($(du -h "$DATA" | cut -f1))"
echo "target:  $DB"
echo "log:     $LOG"

TMP="${DB}.building"
rm -rf "$TMP"
start=$(date +%s)
if ! ./bin/rdf3xload "$TMP" "$DATA" 2>&1 | tee "$LOG"; then
  echo "LOAD FAILED -- leaving $TMP for inspection" >&2; exit 1
fi
mv "$TMP" "$DB"
end=$(date +%s)

{ echo "dataset=$DATA"; echo "dataset_bytes=$(stat -c%s "$DATA")"
  echo "db=$DB"; echo "db_bytes=$(du -sb "$DB" | cut -f1)"
  echo "load_seconds=$((end-start))"; echo "built=$(date -Is)"
} > "$DB.info"
echo
echo "built in $(( (end-start)/60 )) min -- $(du -sh "$DB" | cut -f1)"
cat "$DB.info"
