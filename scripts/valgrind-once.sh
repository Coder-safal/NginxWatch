#!/usr/bin/env bash
# Runs "nginxwatch --once" under Valgrind against a local HTTP server.
# Usage: scripts/valgrind-once.sh path/to/nginxwatch
set -euo pipefail

binary=$(realpath "$1")
work=$(mktemp -d)
server_pid=""
cleanup() {
  if [[ -n "$server_pid" ]]; then kill "$server_pid" 2>/dev/null || true; fi
  rm -rf "$work"
}
trap cleanup EXIT

port=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
python3 -m http.server --bind 127.0.0.1 --directory "$work" "$port" >/dev/null 2>&1 &
server_pid=$!
for _ in $(seq 50); do
  if python3 -c "import socket,sys; socket.create_connection(('127.0.0.1', int(sys.argv[1])), 1)" "$port" 2>/dev/null; then
    break
  fi
  sleep 0.1
done

mkdir "$work/sites"
printf 'server { listen %s; server_name valgrind.invalid; }\n' "$port" > "$work/sites/site.conf"
printf 'nginx_dir = %s\ncheck_public = 0\nlog_file = %s\n' "$work/sites" "$work/events.log" > "$work/monitor.conf"

valgrind --error-exitcode=99 --leak-check=full --errors-for-leak-kinds=definite,indirect \
  "$binary" -c "$work/monitor.conf" --once
