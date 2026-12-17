#!/usr/bin/env bash
# Generates include/exponential/types.hpp, include/exponential/operations.hpp and src/api.cpp from
# schema/exponential-$CONTRACT.openapi.json (scripts/generate.py, Python 3).
set -euo pipefail
cd "$(dirname "$0")/.."
# CONTRACT=core|extended picks the kernel document (scripts/sync-contract.sh); default core
CONTRACT=${CONTRACT:-core}
case "$CONTRACT" in core|extended) ;; *) echo "FAIL CONTRACT=$CONTRACT: use core or extended" >&2; exit 1 ;; esac
python3 scripts/generate.py schema/exponential-$CONTRACT.openapi.json .
