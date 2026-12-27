#!/usr/bin/env bash
set -euo pipefail
while true; do
  printf '=== %s ===\n' "$(date -u '+%Y-%m-%dT%H:%M:%SZ')"
  free -h
  df -h / /build/yarp 2>/dev/null || df -h /
  sleep 60
done
