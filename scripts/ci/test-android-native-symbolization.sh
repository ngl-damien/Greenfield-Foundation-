#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "$script_dir/android-native-symbolization.sh"

tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

empty_log="$tmp_dir/empty.log"
missing_log="$tmp_dir/missing.log"
populated_log="$tmp_dir/populated.log"
: > "$empty_log"

empty_result="$(extract_native_pc_addresses "$empty_log")"
if [[ -n "$empty_result" ]]; then
  echo "Expected no addresses from an empty log; got: $empty_result" >&2
  exit 1
fi

missing_result="$(extract_native_pc_addresses "$missing_log")"
if [[ -n "$missing_result" ]]; then
  echo "Expected no addresses from a missing log; got: $missing_result" >&2
  exit 1
fi

cat > "$populated_log" <<'LOG'
12-28 08:48:12.000  100  100 F libc: Fatal signal 11 (SIGSEGV), code 1
12-28 08:48:12.001  100  100 F DEBUG: #00 pc 00000000000000ff  /data/app/libngl_native.so
12-28 08:48:12.002  100  100 F DEBUG: #01 pc 0000000000000010  /data/app/libngl_native.so
12-28 08:48:12.003  100  100 F DEBUG: #02 pc 00000000000000ff  /data/app/libngl_native.so
LOG

expected=$'0x0000000000000010\n0x00000000000000ff'
actual="$(extract_native_pc_addresses "$populated_log")"
if [[ "$actual" != "$expected" ]]; then
  printf 'Expected addresses:\n%s\nActual addresses:\n%s\n' "$expected" "$actual" >&2
  exit 1
fi

echo "android native symbolization extraction: 3 cases passed"
