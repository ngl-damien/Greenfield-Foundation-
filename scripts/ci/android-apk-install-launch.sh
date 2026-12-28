#!/usr/bin/env bash
# Install and launch the exact APK produced by the Android CI build.
# Usage: android-apk-install-launch.sh APK PACKAGE COMPONENT
set -euo pipefail

if [[ "$#" -ne 3 ]]; then
  echo "Usage: $0 APK PACKAGE COMPONENT" >&2
  exit 2
fi

apk_path="$1"
package_name="$2"
component_name="$3"
adb_bin="${ADB_BIN:-adb}"
adb_timeout="${NGL_ADB_TIMEOUT_SECONDS:-30}"
run_adb() { timeout "$adb_timeout" "$adb_bin" "$@"; }

if [[ ! -f "$apk_path" || ! -s "$apk_path" ]]; then
  echo "::error::Debug APK is missing or empty: $apk_path" >&2
  exit 1
fi

run_adb install -r "$apk_path"
run_adb logcat -c
run_adb shell am force-stop "$package_name" >/dev/null 2>&1 || true
launch_output="$(run_adb shell am start -W -n "$component_name")"
printf '%s\n' "$launch_output"
if ! grep -Eq '^Status: ok\r?
settle_seconds="${NGL_LAUNCH_SETTLE_SECONDS:-2}"
sleep "$settle_seconds"

pid_output="$(run_adb shell pidof "$package_name" 2>/dev/null | tr -d '\r' || true)"
if [[ -z "${pid_output//[[:space:]]/}" ]]; then
  echo "::error::Installed APK did not remain running after launcher activity start." >&2
  exit 1
fi

crash_output="$(run_adb logcat -d -v brief -s AndroidRuntime:E libc:F)"
if grep -Eqi 'FATAL EXCEPTION|Fatal signal' <<< "$crash_output"; then
  echo "::error::Installed APK emitted a fatal runtime signal during launch." >&2
  printf '%s\n' "$crash_output" >&2
  exit 1
fi

printf 'APK install/launch smoke test passed: package=%s pid=%s component=%s\n' \
  "$package_name" "$pid_output" "$component_name"
 <<< "$launch_output"; then
  echo "::error::Android did not confirm a successful launcher activity start." >&2
  exit 1
fi

settle_seconds="${NGL_LAUNCH_SETTLE_SECONDS:-2}"
sleep "$settle_seconds"

pid_output="$(run_adb shell pidof "$package_name" 2>/dev/null | tr -d '\r' || true)"
if [[ -z "${pid_output//[[:space:]]/}" ]]; then
  echo "::error::Installed APK did not remain running after launcher activity start." >&2
  exit 1
fi

crash_output="$(run_adb logcat -d -v brief -s AndroidRuntime:E libc:F 2>/dev/null || true)"
if grep -Eqi 'FATAL EXCEPTION|Fatal signal' <<< "$crash_output"; then
  echo "::error::Installed APK emitted a fatal runtime signal during launch." >&2
  printf '%s\n' "$crash_output" >&2
  exit 1
fi

printf 'APK install/launch smoke test passed: package=%s pid=%s component=%s\n' \
  "$package_name" "$pid_output" "$component_name"
