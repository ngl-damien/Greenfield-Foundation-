#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 <androidTest-apk> <target-apk> <target-package> <test-class#method> <expected-position-hex|-> <output-file>" >&2
  exit 2
}

[[ "$#" -eq 6 ]] || usage

test_apk="$1"
target_apk="$2"
target_package="$3"
test_method="$4"
expected_position_hex="$5"
output_file="$6"
adb_bin="${ADB_BIN:-adb}"
timeout_seconds="${NGL_ADB_TIMEOUT_SECONDS:-120}"

if [[ ! -s "$test_apk" ]]; then
  echo "::error::Android instrumentation APK is missing or empty: $test_apk" >&2
  exit 1
fi
if [[ ! -s "$target_apk" ]]; then
  echo "::error::Android target APK is missing or empty: $target_apk" >&2
  exit 1
fi
if [[ ! "$target_package" =~ ^[A-Za-z0-9._]+$ ]]; then
  echo "::error::Target package contains unsupported characters." >&2
  exit 1
fi
if [[ "$expected_position_hex" != "-" && ! "$expected_position_hex" =~ ^([[:xdigit:]]{2})+$ ]]; then
  echo "::error::Expected position baseline must be '-' or non-empty, even-length hexadecimal." >&2
  exit 1
fi
if [[ ! "$timeout_seconds" =~ ^[0-9]+([.][0-9]+)?$ ]] || [[ "$timeout_seconds" == "0" ]]; then
  echo "::error::NGL_ADB_TIMEOUT_SECONDS must be a positive number." >&2
  exit 1
fi

mkdir -p "$(dirname -- "$output_file")"

# connectedDebugAndroidTest removes both the target and test packages after its
# run on this AGP version. Reinstall both APKs before invoking instrumentation
# directly; installing only the test APK leaves no target package to attach to.
echo "Installing the Android target APK: $target_apk"
timeout "$timeout_seconds" "$adb_bin" install -r "$target_apk"

echo "Installing the Android instrumentation APK: $test_apk"
timeout "$timeout_seconds" "$adb_bin" install -r "$test_apk"

echo "Inspecting installed instrumentation runners targeting $target_package"
instrumentation_list="$(timeout "$timeout_seconds" "$adb_bin" shell pm list instrumentation | tr -d '\r')"
printf '%s\n' "$instrumentation_list"

mapfile -t instrumentation_components < <(
  printf '%s\n' "$instrumentation_list" |
    awk -v target="(target=$target_package)" '
      index($0, target) {
        sub(/^instrumentation:/, "")
        sub(/[[:space:]]+\(.*/, "")
        if (length($0) > 0) print
      }
    '
)

if [[ "${#instrumentation_components[@]}" -ne 1 ]]; then
  echo "::error::Expected exactly one installed instrumentation runner for $target_package; found ${#instrumentation_components[@]}." >&2
  exit 1
fi

instrumentation_component="${instrumentation_components[0]}"
echo "Running $test_method with $instrumentation_component"

instrumentation_args=(-e class "$test_method")
if [[ "$expected_position_hex" != "-" ]]; then
  instrumentation_args+=(-e expectedPositionHex "$expected_position_hex")
fi

set +e
timeout "$timeout_seconds" "$adb_bin" shell am instrument -w \
  "${instrumentation_args[@]}" \
  "$instrumentation_component" 2>&1 | tee "$output_file"
instrumentation_status=$?
set -e

if [[ "$instrumentation_status" -ne 0 ]]; then
  echo "::error::Android instrumentation runner exited with status $instrumentation_status." >&2
  exit "$instrumentation_status"
fi
if grep -q 'FAILURES!!!' "$output_file" ||
   ! grep -Eq 'OK \([0-9]+ tests?\)' "$output_file"; then
  echo "::error::Android instrumentation did not report a clean JUnit success." >&2
  exit 1
fi

echo "Android process-restart instrumentation passed."
