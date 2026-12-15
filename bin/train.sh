#!/usr/bin/env bash
# Run a training executable from build/ and record the run under data/runs/.
set -euo pipefail

usage() {
  cat <<EOF
Usage: bin/train.sh [--detach] <app> [app args...]

  <app>      name of an executable in build/
  --detach   run in the background; follow it with bin/monitor.sh

Each run gets data/runs/<app>-<timestamp>/ containing:
  command    the command line and git commit
  pid        process id of the run
  train.log  combined stdout and stderr
  exit_code  written when the run ends
EOF
}

detach=false
case "${1:-}" in
  -h|--help) usage; exit 0 ;;
  --detach) detach=true; shift ;;
esac
[[ $# -ge 1 ]] || { usage >&2; exit 2; }

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
app="$1"; shift
binary="$root/build/$app"
[[ -f "$binary" && -x "$binary" ]] || {
  echo "train.sh: $binary not found; run 'make' first" >&2; exit 1; }

run_dir="$root/data/runs/$app-$(date +%Y%m%d-%H%M%S)-$$"
mkdir -p "$run_dir"
{
  printf '%q ' "$binary" "$@"; echo
  echo "commit: $(git -C "$root" describe --always --dirty 2>/dev/null || echo unknown)"
} > "$run_dir/command"

cd "$root"

run() {
  local code=0
  "$binary" "$@" > "$run_dir/train.log" 2>&1 &
  local pid=$!
  echo "$pid" > "$run_dir/pid"
  trap 'kill -TERM "$pid" 2>/dev/null || true' INT TERM
  wait "$pid" || code=$?
  # A trapped signal interrupts wait, so wait again for the app to shut down.
  while kill -0 "$pid" 2>/dev/null; do code=0; wait "$pid" || code=$?; done
  echo "$code" > "$run_dir/exit_code"
  return "$code"
}

echo "run: ${run_dir#"$root"/}"
touch "$run_dir/train.log"

if $detach; then
  (trap '' HUP; run "$@") < /dev/null > /dev/null 2>&1 &
  disown
else
  tail -n +1 -f "$run_dir/train.log" &
  tail_pid=$!
  code=0
  run "$@" || code=$?
  sleep 0.5  # let tail print the last lines
  kill "$tail_pid" 2>/dev/null || true
  exit "$code"
fi
