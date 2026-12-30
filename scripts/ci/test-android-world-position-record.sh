#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
validator="$root/scripts/ci/validate-world-position-record.sh"
valid="$(printf 'NGLPOS2\nresearch_observatory\nc09179eb\n' | od -An -v -tx1 | tr -d ' \n')"
bash "$validator" "$valid" research_observatory c09179eb
valid_archive="$(printf 'NGLPOS2\nevidence_archive\nf3a69bc9\n' | od -An -v -tx1 | tr -d ' \n')"
bash "$validator" "$valid_archive" evidence_archive f3a69bc9
if bash "$validator" "$valid" guild_hall c09179eb >/dev/null 2>&1; then echo "wrong location unexpectedly accepted" >&2; exit 1; fi
if bash "$validator" "$valid" research_observatory deadbeef >/dev/null 2>&1; then echo "wrong checksum unexpectedly accepted" >&2; exit 1; fi
if bash "$validator" "NGLPOS2\nresearch_observatory\nc09179eb\n" research_observatory c09179eb >/dev/null 2>&1; then echo "raw text unexpectedly accepted as hex" >&2; exit 1; fi
if bash "$validator" abc research_observatory c09179eb >/dev/null 2>&1; then echo "odd-length hex unexpectedly accepted" >&2; exit 1; fi
echo "android world-position record tests: 6 cases passed"
