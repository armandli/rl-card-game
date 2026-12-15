#!/usr/bin/env bash
# Show training runs recorded by bin/train.sh.
set -euo pipefail

usage() {
  cat <<EOF
Usage: bin/monitor.sh [run]     follow a run's log (default: the latest run)
       bin/monitor.sh --list    list all runs and their status
EOF
}

runs="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/data/runs"

status() {
  if [[ -f "$1/exit_code" ]]; then echo "exited ($(<"$1/exit_code"))"
  elif [[ -f "$1/pid" ]] && kill -0 "$(<"$1/pid")" 2>/dev/null; then echo "running"
  else echo "stopped"
  fi
}

case "${1:-}" in
  -h|--help) usage; exit 0 ;;
  --list)
    for dir in "$runs"/*/; do
      [[ -d "$dir" ]] || continue
      printf '%-14s %s\n' "$(status "${dir%/}")" "$(basename "$dir")"
    done
    exit 0 ;;
  "") run="$(ls -t "$runs" | head -n 1)" ;;
  *) run="$(basename "$1")" ;;
esac

[[ -n "$run" && -d "$runs/$run" ]] || { echo "monitor.sh: no such run" >&2; exit 1; }

dir="$runs/$run"
state="$(status "$dir")"
echo "run: $run [$state]"
cat "$dir/command"
echo
if [[ "$state" == running ]]; then
  exec tail -n 50 -f "$dir/train.log"
fi
tail -n 50 "$dir/train.log"
