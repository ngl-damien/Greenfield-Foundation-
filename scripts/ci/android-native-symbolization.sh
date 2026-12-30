#!/usr/bin/env bash
# Extract unique native PC addresses from Android logcat without failing on no matches.
# The caller may run with bash -euo pipefail; an empty address set is valid.
extract_native_pc_addresses() {
  local log_file="${1:-}"
  if [[ -z "$log_file" || ! -f "$log_file" ]]; then
    return 0
  fi

  {
    grep -Eo 'pc [0-9a-f]+' "$log_file" || true
  } | awk '{print "0x"$2}' | sort -u
}
