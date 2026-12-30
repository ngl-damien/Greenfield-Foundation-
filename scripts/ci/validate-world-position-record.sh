#!/usr/bin/env bash
set -euo pipefail
usage() { echo "Usage: $0 <record-hex> <expected-location> <expected-checksum>" >&2; exit 2; }
[ "$#" -eq 3 ] || usage
record_hex="$1"; location="$2"; checksum="$3"
[[ "$record_hex" =~ ^([[:xdigit:]][[:xdigit:]])+$ ]] || { echo "Position record must be non-empty even-length hexadecimal." >&2; exit 1; }
[[ "$location" =~ ^[a-z0-9_]+$ ]] || { echo "Expected location must be a lowercase identifier." >&2; exit 1; }
[[ "$checksum" =~ ^[[:xdigit:]]{8}$ ]] || { echo "Expected checksum must contain exactly eight hexadecimal characters." >&2; exit 1; }
expected_hex="$(printf 'NGLPOS2\n%s\n%s\n' "$location" "$checksum" | od -An -v -tx1 | tr -d ' \n')"
if [[ "$record_hex" != "$expected_hex" ]]; then echo "Position record bytes do not match expected NGLPOS2 location/checksum." >&2; exit 1; fi
