#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
helper="$script_dir/android-apk-install-launch.sh"
tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

fake_adb="$tmp_dir/fake-adb"
apk="$tmp_dir/app-debug.apk"
empty_apk="$tmp_dir/empty.apk"
printf "fixture-apk" > "$apk"
: > "$empty_apk"

cat > "$fake_adb" <<'ADB'
#!/usr/bin/env bash
set -euo pipefail
if [[ "$1" == install ]]; then
  [[ "${FAKE_ADB_INSTALL_FAIL:-0}" != 1 ]] || exit 41
  if [[ "${FAKE_ADB_INSTALL_HANG:-0}" == 1 ]]; then sleep 2; fi
  [[ -s "${3:-}" ]] || exit 42
  exit 0
fi
if [[ "$1" == logcat && "$2" == -c ]]; then exit 0; fi
if [[ "$1" == shell && "$2" == am && "$3" == force-stop ]]; then exit 0; fi
if [[ "$1" == shell && "$2" == am && "$3" == start ]]; then
  [[ "${FAKE_ADB_LAUNCH_FAIL:-0}" != 1 ]] || exit 43
  if [[ "${FAKE_ADB_LAUNCH_BAD_STATUS:-0}" == 1 ]]; then echo "Status: timeout"; exit 0; fi
  echo "Status: ok"
  exit 0
fi
if [[ "$1" == shell && "$2" == pidof ]]; then
  [[ "${FAKE_ADB_NO_PID:-0}" != 1 ]] || exit 0
  echo 1234
  exit 0
fi
if [[ "$1" == logcat && "$2" == -d ]]; then
  if [[ "${FAKE_ADB_CRASH_LOG:-0}" == 1 ]]; then
    echo "FATAL EXCEPTION: main"
  fi
  exit 0
fi
exit 44
ADB
chmod +x "$fake_adb"

export ADB_BIN="$fake_adb"
export NGL_LAUNCH_SETTLE_SECONDS=0
component="com.nogaslabs.greenfield.debug/com.nogaslabs.greenfield.ObjectiveEntryActivity"
package="com.nogaslabs.greenfield.debug"

bash "$helper" "$apk" "$package" "$component"

expect_failure() {
  local label="$1"
  shift
  if env ADB_BIN="$fake_adb" NGL_LAUNCH_SETTLE_SECONDS=0 "$@" bash "$helper" "$apk" "$package" "$component"; then
    echo "Expected failure: $label" >&2
    exit 1
  fi
}

if bash "$helper" "$tmp_dir/missing.apk" "$package" "$component"; then
  echo "Expected failure: missing APK" >&2
  exit 1
fi
if bash "$helper" "$empty_apk" "$package" "$component"; then
  echo "Expected failure: empty APK" >&2
  exit 1
fi
expect_failure "install failure" FAKE_ADB_INSTALL_FAIL=1
expect_failure "ADB install timeout" NGL_ADB_TIMEOUT_SECONDS=0.1 FAKE_ADB_INSTALL_HANG=1
expect_failure "launch failure" FAKE_ADB_LAUNCH_FAIL=1
expect_failure "launch status not ok" FAKE_ADB_LAUNCH_BAD_STATUS=1
expect_failure "process exited after launch" FAKE_ADB_NO_PID=1
expect_failure "fatal runtime signal" FAKE_ADB_CRASH_LOG=1

echo "android APK install/launch smoke tests: 9 cases passed"
