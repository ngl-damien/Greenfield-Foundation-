#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
helper="$script_dir/android-instrumentation-runner.sh"
tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

fake_adb="$tmp_dir/fake-adb"
test_apk="$tmp_dir/app-debug-androidTest.apk"
target_apk="$tmp_dir/app-debug.apk"
output_file="$tmp_dir/restart-stage.txt"
adb_log="$tmp_dir/adb.log"
printf 'instrumentation-apk-fixture' > "$test_apk"
printf 'target-apk-fixture' > "$target_apk"

cat > "$fake_adb" <<'ADB'
#!/usr/bin/env bash
set -euo pipefail
printf '<%s>\n' "$@" >> "$FAKE_ADB_LOG"

if [[ "$1" == install && "$2" == -r ]]; then
  case "$3" in
    *androidTest*)
      [[ "${FAKE_ADB_TEST_INSTALL_FAIL:-0}" != 1 ]] || exit 41
      ;;
    *)
      [[ "${FAKE_ADB_TARGET_INSTALL_FAIL:-0}" != 1 ]] || exit 40
      ;;
  esac
  [[ -s "${3:-}" ]] || exit 42
  echo "Success"
  exit 0
fi

if [[ "$1" == shell && "$2" == pm && "$3" == list && "$4" == instrumentation ]]; then
  printf '%s\n' "${FAKE_ADB_RUNNERS:-instrumentation:com.nogaslabs.greenfield.debug.test/androidx.test.runner.AndroidJUnitRunner (target=com.nogaslabs.greenfield.debug)}"
  exit 0
fi

if [[ "$1" == shell && "$2" == am && "$3" == instrument ]]; then
  [[ "${FAKE_ADB_INSTRUMENT_FAIL:-0}" != 1 ]] || {
    echo "FAILURES!!!"
    exit 43
  }
  if [[ "${FAKE_ADB_BAD_SUMMARY:-0}" == 1 ]]; then
    echo "INSTRUMENTATION_CODE: -1"
    exit 0
  fi
  if [[ "${FAKE_ADB_ZERO_TESTS:-0}" == 1 ]]; then
    echo "OK (0 tests)"
    exit 0
  fi
  echo "INSTRUMENTATION_STATUS: stream="
  echo "OK (1 test)"
  exit 0
fi

exit 44
ADB
chmod +x "$fake_adb"

target_package="com.nogaslabs.greenfield.debug"
test_method="com.nogaslabs.greenfield.NativeWorldLaunchTest#nativeWorldPositionSurvivesHostOrchestratedProcessRelaunch"
expected_hex="4e474c504f53320a6775696c645f68616c6c0a"

run_helper() {
  env ADB_BIN="$fake_adb" FAKE_ADB_LOG="$adb_log" NGL_ADB_TIMEOUT_SECONDS=2 \
    bash "$helper" "$@"
}

helper_log="$tmp_dir/restart-helper.log"
run_helper "$test_apk" "$target_apk" "$target_package" "$test_method" "$expected_hex" "$output_file" > "$helper_log"

# Movement tests run before the host captures a position baseline. The '-' sentinel
# must omit expectedPositionHex rather than passing a fake/empty value to the runner.
movement_log="$tmp_dir/movement-adb.log"
movement_output="$tmp_dir/movement-stage.txt"
movement_helper_log="$tmp_dir/movement-helper.log"
env ADB_BIN="$fake_adb" FAKE_ADB_LOG="$movement_log" NGL_ADB_TIMEOUT_SECONDS=2 \
  bash "$helper" "$test_apk" "$target_apk" "$target_package" \
  "com.nogaslabs.greenfield.NativeWorldLaunchTest#nativeWorldTapMovesToAdjacentLocationAndPersists" \
  "-" "$movement_output" > "$movement_helper_log"
grep -Fq 'nativeWorldTapMovesToAdjacentLocationAndPersists' "$movement_log"
if grep -Fq '<expectedPositionHex>' "$movement_log"; then
  echo "Movement invocation must not receive a restart baseline." >&2
  exit 1
fi
grep -Fq '<install>' "$adb_log"
grep -Fq '<-r>' "$adb_log"
grep -Fq "<$target_apk>" "$adb_log"
grep -Fq "<$test_apk>" "$adb_log"
grep -Fq '<expectedPositionHex>' "$adb_log"
grep -Fq "<$expected_hex>" "$adb_log"
grep -Fq 'OK (1 test)' "$output_file"
grep -Fq 'Android instrumentation passed.' "$helper_log"
grep -Fq 'Android instrumentation passed.' "$movement_helper_log"
target_install_line="$(grep -nF "<$target_apk>" "$adb_log" | head -n 1 | cut -d: -f1)"
test_install_line="$(grep -nF "<$test_apk>" "$adb_log" | head -n 1 | cut -d: -f1)"
[[ "$target_install_line" -lt "$test_install_line" ]]

expect_failure() {
  local label="$1"
  shift
  if env ADB_BIN="$fake_adb" FAKE_ADB_LOG="$adb_log" NGL_ADB_TIMEOUT_SECONDS=2 "$@" \
    bash "$helper" "$test_apk" "$target_apk" "$target_package" "$test_method" "$expected_hex" "$output_file"; then
    echo "Expected failure: $label" >&2
    exit 1
  fi
}

if run_helper "$tmp_dir/missing-test.apk" "$target_apk" "$target_package" "$test_method" "$expected_hex" "$output_file"; then
  echo "Expected failure: missing instrumentation APK" >&2
  exit 1
fi
if run_helper "$test_apk" "$tmp_dir/missing-target.apk" "$target_package" "$test_method" "$expected_hex" "$output_file"; then
  echo "Expected failure: missing target APK" >&2
  exit 1
fi
if run_helper "$test_apk" "$target_apk" "$target_package" "$test_method" "not-hex" "$output_file"; then
  echo "Expected failure: malformed baseline hex" >&2
  exit 1
fi

expect_failure "no matching runner" FAKE_ADB_RUNNERS="instrumentation:com.other.test/androidx.test.runner.AndroidJUnitRunner (target=com.other.app)"
expect_failure "ambiguous runners" FAKE_ADB_RUNNERS=$'instrumentation:one.test/Runner (target=com.nogaslabs.greenfield.debug)\ninstrumentation:two.test/Runner (target=com.nogaslabs.greenfield.debug)'
expect_failure "target APK installation failure" FAKE_ADB_TARGET_INSTALL_FAIL=1
expect_failure "instrumentation APK installation failure" FAKE_ADB_TEST_INSTALL_FAIL=1
expect_failure "instrumentation failure" FAKE_ADB_INSTRUMENT_FAIL=1
expect_failure "missing JUnit success summary" FAKE_ADB_BAD_SUMMARY=1
expect_failure "zero executed tests" FAKE_ADB_ZERO_TESTS=1

echo "android target/instrumentation APK install/runner tests: 11 cases passed"
